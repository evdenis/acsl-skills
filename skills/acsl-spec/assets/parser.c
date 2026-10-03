/*
 * Parsing untrusted, length-prefixed input: the contract shapes in
 * acsl-spec/references/parsers.md, on a toy TLV format (1-byte tag, 1-byte length < 0x80,
 * then the value). Proves under wp.sh with its default flags, smoke-clean; the one goal left is
 * the function-pointer value in dispatch(), which wp.sh lists as ASSUME.
 */
#include <stdint.h>

typedef uint8_t  u8;
typedef uint32_t u32;

/*
 * One element. The input buffer may be NULL and the body tests it, so the contract says so.
 * The outputs are never tested, so the contract requires them valid: contract and body agree.
 */
/*@
  requires window: buf == \null || \valid_read(buf + (0 .. len - 1));
  requires out:    \valid(tag) && \valid(vlen) && \valid(eaten);
  requires sep:    \separated(tag, vlen, eaten, buf + (0 .. len - 1));

  terminates \true;
  exits      \false;
  assigns    *tag, *vlen, *eaten;

  ensures    sign:     \result == 0 || \result == -1;
  ensures    progress: \result == 0 ==> 2 <= *eaten <= len;
  ensures    exact:    \result == 0 ==> *eaten == 2 + *vlen;
  ensures    tag:      \result == 0 ==> *tag == buf[0];
  // `init` is for the EVA pipeline (frama-c-wp/references/eva-wp.md): EVA flags the caller's
  // read of eaten as possibly uninitialised, and WP can close that only from this clause.
  // \initialized(tag) would not prove: *tag copies buf[0], whose own status is unknown.
  ensures    init:     \result == 0 ==> \initialized(vlen) && \initialized(eaten);
  ensures    short:    (buf == \null || len < 2) ==> \result == -1;
*/
int parse_tlv(const u8 *buf, u32 len, u8 *tag, u32 *vlen, u32 *eaten)
{
  u32 l;

  if (buf == 0 || len < 2)
    return -1;
  l = buf[1];
  if (l >= 0x80)
    return -1;
  if (len - 2 < l)          /* subtraction form: len >= 2 is known here, len - 2 cannot wrap */
    return -1;
  *tag = buf[0];
  *vlen = l;
  *eaten = 2 + l;
  return 0;
}

/*
 * A sequence of elements, addressed as (base, off, len) so that every offset a caller gets
 * back is absolute. The pointer is formed only once the window is known to be non-empty:
 * -warn-invalid-pointer (on by default in wp.sh) makes `base + off` a goal.
 */
/*@
  requires bound:  off + len <= UINT32_MAX;
  requires window: base == \null || \valid_read(base + (off .. off + len - 1));
  requires out:    \valid(count);
  requires sep:    \separated(count, base + (off .. off + len - 1));

  terminates \true;
  exits      \false;
  assigns    *count;

  ensures    sign:  \result == 0 || \result == -1;
  ensures    count: \result == 0 ==> 2 * *count <= len;
  ensures    null:  base == \null ==> \result == -1;
*/
int count_tlvs(const u8 *base, u32 off, u32 len, u32 *count)
{
  const u8 *buf;
  u32 remain = len, n = 0, vlen, eaten;
  u8 tag;

  if (base == 0)
    return -1;
  if (len == 0) {           /* empty window: nothing says base + off points anywhere, */
    *count = 0;             /* and forming it would be undefined behaviour            */
    return 0;
  }
  buf = base + off;
  /*@ assert rebase: \valid_read(buf + (0 .. len - 1)); */

  /*@
    loop invariant bound:  remain <= len;
    loop invariant window: remain > 0 ==> \valid_read(buf + (0 .. remain - 1));
    loop invariant count:  2 * n <= len - remain;
    loop assigns buf, remain, n, tag, vlen, eaten;
    loop variant remain;
  */
  while (remain > 0) {
    if (parse_tlv(buf, remain, &tag, &vlen, &eaten) != 0)
      return -1;
    buf += eaten;           /* the fixed triple: advance, shrink, count */
    remain -= eaten;        /* parse_tlv's `progress` makes this underflow-free ... */
    n++;                    /* ... and its lower bound is what decreases the variant */
  }
  *count = n;
  return 0;
}

/*
 * Table-driven dispatch. Every handler has the same contract, the lookup exports table
 * membership, and the call site names the target set twice: as an assert WP proves from the
 * const table, and as `calls`, which WP needs to check each target's contract.
 */
/*@
  requires window: n > 0 ==> \valid_read(v + (0 .. n - 1));
  terminates \true;
  exits      \false;
  assigns    \nothing;
  ensures    sign: \result <= 0;
*/
static int h_int(const u8 *v, u32 n) { return (n == 0 || v[0] >= 0x80) ? -1 : 0; }

/*@
  requires window: n > 0 ==> \valid_read(v + (0 .. n - 1));
  terminates \true;
  exits      \false;
  assigns    \nothing;
  ensures    sign: \result <= 0;
*/
static int h_bool(const u8 *v, u32 n) { return (n == 1 && (v[0] == 0 || v[0] == 0xff)) ? 0 : -1; }

typedef int (*handler)(const u8 *v, u32 n);
struct entry { u8 tag; handler fn; };

static const struct entry table[] = { { 0x02, h_int }, { 0x01, h_bool } };
#define NUM_ENTRIES (sizeof(table) / sizeof(table[0]))

/*@
  terminates \true;
  exits      \false;
  // not \nothing: WP wants the \from of a returned pointer (wp:pedantic-assigns)
  assigns    \result \from tag, table[0 .. NUM_ENTRIES - 1];
  ensures    member: \result != \null ==>
               \exists integer i; 0 <= i < NUM_ENTRIES && \result == &table[i];
*/
static const struct entry *find(u8 tag)
{
  u32 k;

  /*@
    loop invariant bound: 0 <= k <= NUM_ENTRIES;
    loop assigns k;
    loop variant NUM_ENTRIES - k;
  */
  for (k = 0; k < NUM_ENTRIES; k++)
    if (table[k].tag == tag)
      return &table[k];
  return 0;
}

/*@
  requires window: n > 0 ==> \valid_read(v + (0 .. n - 1));
  terminates \true;
  exits      \false;
  assigns    \nothing;
  ensures    sign: \result <= 0;
*/
int dispatch(u8 tag, const u8 *v, u32 n)
{
  const struct entry *e = find(tag);

  if (e == 0)
    return -1;
  /*@ assert target: e->fn \in { h_int, h_bool }; */
  /*@ calls h_int, h_bool; */
  return e->fn(v, n);
}
