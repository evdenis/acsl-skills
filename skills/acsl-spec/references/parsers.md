# Parsers and decoders over untrusted input

Code that consumes a length-prefixed byte buffer: ASN.1/DER, TLV, packet headers, file
formats. The shapes below come from a ~20k-line certificate parser whose RTE-freeness is
proved on Frama-C 33. Every one of them works with WP alone. `assets/parser.c` uses all of
them and proves 161/162 under `frama-c-wp/scripts/wp.sh`, smoke-clean [v]. The one goal left
is a function-pointer value WP cannot express, which `wp.sh` lists as an assumption
(`## Constant tables and dispatch`).

## The cursor contract

Every element parser has the same signature shape (buffer, length, outputs, and `eaten`, the
number of bytes consumed) and the same contract skeleton:

```c
/*@ requires window: buf == \null || \valid_read(buf + (0 .. len - 1));
    requires out:    \valid(tag) && \valid(vlen) && \valid(eaten);
    requires sep:    \separated(tag, vlen, eaten, buf + (0 .. len - 1));
    terminates \true;
    exits      \false;
    assigns    *tag, *vlen, *eaten;
    ensures    sign:     \result == 0 || \result == -1;
    ensures    progress: \result == 0 ==> 2 <= *eaten <= len;
    ensures    short:    (buf == \null || len < 2) ==> \result == -1;
*/
int parse_tlv(const u8 *buf, u32 len, u8 *tag, u32 *vlen, u32 *eaten);
```

**`progress` is the clause the caller cannot do without.** Both halves are load-bearing:

- the upper bound, `*eaten <= len`, makes the caller's `remain -= eaten` provably free of
  unsigned underflow;
- the strict lower bound, `1 <= *eaten` or more, is what makes the caller's
  `loop variant remain` decrease.

Drop either one and the caller fails for a reason that looks like its own bug.

**Errors without behaviors.** A parser has one success case and many error causes. Write the
sign as one clause and every success fact guarded by `\result == 0`. State the error causes a
caller relies on as implications on the inputs (`short` above). This is simpler than a
behavior per cause, which would have to be `complete` and `disjoint` over every malformed
input. Switch to behaviors when the cases genuinely partition the input and each has its own
postcondition.

Error *values* stay out of the contract. A distinct negative code per failure site, built from
the file and line, is useful for debugging; the contract only constrains the sign.

## Absolute offsets: `(base, off, len)`

When results must point back into the whole input (offsets of fields inside a certificate),
pass the base pointer and an offset instead of an advanced pointer:

```c
/*@ requires bound:  off + len <= UINT32_MAX;
    requires window: base == \null || \valid_read(base + (off .. off + len - 1));
*/
```

- `bound` makes every `off + k` with `k <= len` overflow-free. ACSL arithmetic is unbounded,
  so write it without `(u64)` casts: in a specification they change nothing.
- Rebase **after** the NULL test and the empty-window test: `buf = base + off;` then
  `/*@ assert rebase: ... */` restating the window over `buf`. Forming `base + off` first is
  undefined behaviour when `base` is NULL. When `len == 0`, the window says nothing about
  `base + off`, so return before forming it. `wp.sh` checks both by default
  (`-warn-invalid-pointer`; `verifiable-c/references/style.md` P40).
- Export **offsets and lengths, not pointers**. A caller holding an integer never has to
  rebuild a pointer from a difference (`frama-c-wp/references/limitations.md` C-11).

## Sequenced sub-parses

A record is a sequence of fields, so the body is a chain of calls each followed by the same
triple:

```c
ret = parse_field(buf, remain, &x, &eaten);
if (ret) goto out;
buf += eaten;  off += eaten;  remain -= eaten;   // `progress` makes remain -= eaten safe
```

Repeated fields are a loop over the remaining window, which is in `references/loops.md`
`## Patterns` (window walk). Neither form needs a relation back to `\at(buf, Pre)` for memory
safety: validity of what is left is enough.

## Postconditions follow what consumers need

An RTE-oriented contract exports exactly the facts that a later RTE check or `requires`
consumes, and no more. A curve-parameter parser ensures `bits <= 571` only because a later
function computes `(bits + 7) / 8 * 2` and requires that bound. When the fact depends on which
handler a table lookup chose, key it on the choice:
`ensures \result == 0 && (*alg)->parse == parse_ec ==> ctx->ec.bits <= 571;`.

Write such a contract from the consumer's side: find the `requires` or RTE goal that fails at
the call, then add the matching `ensures` to the producer.

## Constant tables and dispatch

**Lookup.** Export membership, not the loop:

```c
/*@ assigns \result \from tag, table[0 .. N - 1];
    ensures member: \result != \null ==> \exists integer i; 0 <= i < N && \result == &table[i];
*/
```

- A pointer result wants a `\from`. With `assigns \nothing;` WP warns `wp:pedantic-assigns`
  ("No 'assigns \result \from ...' specification for function ... returning pointer type") [v].
- Size tables with a macro, `#define N (sizeof(table) / sizeof(table[0]))`, never with a
  `const` global count. A macro is a constant WP can use. A `const u16 n` is opaque under
  `-wp-no-init-const`, and a `u8` loop index compared against it is then overflow-safe only by
  Eva.

**Dispatch.** Give every handler a table can hold one identical contract skeleton. At the
indirect call, name the target set twice:

```c
/*@ assert target: e->fn \in { h_int, h_bool }; */   // WP proves it from the const table
/*@ calls h_int, h_bool; */                           // WP checks each target's contract
return e->fn(v, n);
```

With the default `-wp-init-const`, WP proves `target` from the table's initialiser [v]. With
`-wp-no-init-const`, only Eva can (`frama-c-wp/references/eva-wp.md`).

Reading `e->fn` also yields a `pointer_value` goal, `\null == e->fn || \valid_function(e->fn)`,
under the `-warn-invalid-pointer` default. WP cannot prove `\valid_function`, so `wp.sh` lists
the goal as `ASSUME`. Eva proves it.

## Nullability: contract and body agree

The defect to look for first in an existing parser spec:

- `requires p == \null || \valid(p);` is right **only if the body tests `p`** before using it.
- If the body writes `*p` unconditionally, the contract must say `requires \valid(p);`.

The nullable form promises callers that NULL is accepted. WP alone then rejects the write, and
correctly so. In one verified parser about 20 functions get this wrong and prove only because
their callers, and the Eva harness, always pass `&local`. One of them goes further and promises
`ensures (eaten == \null) ==> \result < 0;` on a pointer it never tests, which is false.

The mirror case is noise rather than a bug: `ensures (ctx == \null) ==> \result < 0;` under
`requires \valid(ctx);` is vacuously true. Delete it.

## What an RTE-only specification does not buy

A contract that only says "no runtime error, `eaten` in bounds" leaves the parser free to parse
wrongly. One fully proved parser still had:

- an always-false character-range check (`c < '0' && c > '9'`);
- a missing `remain -= n` after one field;
- a table entry duplicated where a different one was meant;
- an output field overwritten by a later step.

A static analyser found the first two and a later fix the third; the fourth is still there.
For every output a client consumes, add at least one functional `ensures`. Example: a `memcmp`
replacement with no postcondition relating its result to the bytes leaves every caller unable
to prove that an identifier actually matched. Where the specification stays RTE-only, pair it
with differential testing: one project re-parses 250 million real inputs before and after a
change and compares the dumps.

## Contract hygiene at scale

- **Factor the repeated preconditions into one predicate.** Restating the same four or five
  `requires` on dozens of sibling wrappers is where a missing one hides: in one parser, two
  wrappers write through an output pointer but lack the validity clause every sibling carries.
- **One spelling per fact.** Do not mix `\result <= 0` with `\result < 0 || \result == 0`,
  or `NULL` with `\null`. The solver matches syntactically
  (`frama-c-wp/references/auto-active.md` §5), and reviewers do too.
- **Name every clause**, as everywhere (`references/contracts.md`). In a large specification
  with no named clauses, no goal can be isolated with `-wp-prop`; triage goes by line number.
