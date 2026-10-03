/*
 * EVA entry point for acsl-spec/assets/parser.c: the harness shape described in
 * frama-c-wp/references/eva-wp.md (seen only by Frama-C, never by the compiler).
 *
 * What EVA proves from here holds for the inputs below and nothing else: a buffer of at
 * most MAX_LEN unknown bytes, or NULL. Say so when reporting the result.
 *
 * Run from a scratch directory, after `. frama-c-wp/scripts/env.sh` (the unsigned checks
 * are on by default here too; see verifiable-c/references/hostile-c.md):
 *
 *   frama-c parser.c eva-harness.c -pp-annot -warn-invalid-pointer \
 *     -warn-unsigned-overflow -warn-unsigned-downcast \
 *     -rte -then -eva -then -wp -wp-check-memory-model -wp-skip-fct buf_or_null \
 *     -then -report-csv report.csv
 *
 * Measured: EVA leaves 38 alarms, WP proves 92/92, and all 121 properties of the two files
 * end Valid in report.csv. The builtin stubs' rows (FRAMAC_SHARE) are assumed by design.
 */
#ifdef __FRAMAC__
#include <stdint.h>
#include "__fc_builtin.h"

typedef uint8_t  u8;
typedef uint32_t u32;

int parse_tlv(const u8 *buf, u32 len, u8 *tag, u32 *vlen, u32 *eaten);
int count_tlvs(const u8 *base, u32 off, u32 len, u32 *count);
int dispatch(u8 tag, const u8 *v, u32 n);

#define MAX_LEN 64u
static u8 input[MAX_LEN];

/*
 * The one input generator: unknown contents, a length in [0, MAX_LEN], and NULL or not.
 * Its contract is what WP sees at each call in main; EVA checks it against the body, which
 * WP is told to skip (-wp-skip-fct buf_or_null) because of the cast to char *.
 */
/*@
  requires   valid: \valid(len);
  requires   sep:   \separated(len, input + (0 .. MAX_LEN - 1));
  assigns    input[0 .. MAX_LEN - 1], *len, Frama_C_entropy_source \from Frama_C_entropy_source;
  ensures    len:   *len <= MAX_LEN;
  ensures    buf:   \result == \null || \result == &input[0];
*/
static const u8 *buf_or_null(u32 *len)
{
  Frama_C_make_unknown((char *)input, MAX_LEN);
  *len = Frama_C_unsigned_int_interval(0, MAX_LEN);
  return Frama_C_nondet(0, 1) ? input : 0;
}

/* One block per exported function, each in its most general context. */
int main(void)
{
  int ret = 0;

  {
    u32 len, vlen, eaten;
    u8 tag;
    const u8 *buf = buf_or_null(&len);
    ret |= parse_tlv(buf, len, &tag, &vlen, &eaten);
  }
  {
    u32 len, off, count;
    const u8 *base = buf_or_null(&len);
    off = Frama_C_unsigned_int_interval(0, len);    /* split the window: base + off .. */
    /*@ assert off <= len; */
    len -= off;                                     /* .. with len - off bytes after it */
    ret |= count_tlvs(base, off, len, &count);
  }
  {
    u32 len;
    const u8 *v = buf_or_null(&len);
    u8 tag = (u8)Frama_C_unsigned_int_interval(0, 255);
    if (v != 0)                                     /* dispatch's window needs a real buffer */
      ret |= dispatch(tag, v, len);
  }
  return ret;                                       /* ret |= keeps every call live */
}
#endif
