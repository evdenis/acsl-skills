# C style for provability

**H** = hard requirement: violate it and WP cannot verify the code, or the result cannot be
trusted. **P** = strong preference: violate it and the proof gets slow, brittle or ten times
more annotation.

Each rule states what breaks, with the exact symptom where one was observed.

## Architecture

- **H1 — Split a verified core from an unverified shell.** The core is pure computation over
  caller-supplied memory. The shell owns `malloc`/`free`, I/O, `volatile` MMIO, byte punning,
  `setjmp`, threads. Every hard blocker below is a shell concern.
  *Breaks:* `Allocation, initialization and danglingness not yet implemented` — the core
  becomes unprovable in principle.
- **H2 — Every callee reachable from a verified function has a contract**, `extern`
  declarations and library stubs included. Minimum `assigns`, plus `terminates`/`exits` on a
  declaration without a body, where the defaults would be silent assumptions.
  *Breaks:* `Missing assigns clause (assigns 'everything' instead)`, then cascading timeouts.
- **P3 — Functions ≤ ~50 lines, one loop, ≤ ~4 branches.** VC size grows with path count.
  *Breaks:* `Timeout`/`Stepout`, and `-wp-split` stops helping.
- **P4 — Contract in the header, body and loop annotations in the `.c`.** Mirrors WP's modular
  reading. *Breaks:* `annot:missing-spec <header>:<line>`, and a callee whose postcondition
  looks unusable rather than absent — `references/project-layout.md`.
- **P5 — Shared predicates in guarded `.acsl` headers.** Caller and callee then see
  syntactically identical terms, which is what the solver matches on.

## Data shape

- **H6 — Array parameters are `T *a, size_type n`**, never sentinel-terminated or unsized.
  *Breaks:* `Validity of unsized-array not implemented yet`; `\valid` of `extern T a[]` is
  unprovable.
- **H7 — No pointer casts in verified code.** No `(char*)`, no `void*` round-trips, no punning.
  *Breaks:* `Cast with incompatible pointers types (source: sint32*) (target: sint8*)`, then
  `assigns` degrades to everything, then everything times out. Verified: this times out under
  `Typed`, `Typed+cast`, `Typed+nocast` **and** `Bytes` alike, and `+cast` does not even
  silence the warning.
- **H8 — No unions and no bitfields in verified code.** Use a tagged struct; replace a bitfield
  by an integer field with explicit masks. *Breaks:* `Accessing union fields with Typed model
  might be unsound.` and `Accessing bitfields with Typed model might be unsound.` — and **goals
  still report proved**. The most dangerous silent failure there is.
- **P9 — Prefer flat arrays with index handles over pointer-linked structures.** *Breaks:* a
  linked list with a recursive `valid_list` predicate timed out on all four goals. Model a
  stack as `{data, size, capacity}` over a flat array, never as a chain.
- **P10 — Struct by value for small immutable aggregates; pointer plus `\valid` for anything
  mutated.** By-value structs are pure logic values and prove well. Nested aggregate `assigns`
  may need `-wp-unfold-assigns <n>`.
- **P11 — Minimise globals; give every unavoidable one an explicit `assigns`.** A `static`
  counter with `assigns counter;` proves fully. Omit it and the caller concludes nothing.

## Control flow

- **H12 — Natural loops only: `for`, `while`, `do-while`. Never a `goto` back-edge.**
  *Breaks:* `Non-natural loop detected in function 'f'. This case is not supported yet (skipped
  verification).` — a **User Error that aborts WP for the whole function**, and therefore the
  first thing to fix on existing code.
- **P13 — Forward `goto` to a single cleanup label is fine**; the CFG stays reducible. Two
  interleaved cleanup labels can still form an irreducible region. At scale: a 20k-line parser
  exits about 170 functions through one `out:` label each (nearly 800 `goto out`), with no
  cost to WP.
- **P14 — Early `return` is fine.** WP handles multiple exits natively, including returns from
  inside loops. Single-exit discipline is a MISRA habit, not a WP requirement, and usually
  costs an extra flag variable and an extra invariant.
- **H15 — Every loop carries `loop invariant` (bounds, then properties), `loop assigns`,
  `loop variant`.** *Breaks:* missing `loop assigns` means assigns-everything; a missing bound
  invariant makes the RTE goal on `a[i]` fail.
- **H16 — No statement contracts.** Extract the block into a function. *Breaks:* `Statement
  specifications not yet supported (skipped).` — silently dropped, goals still "prove".
- **H17 — No indirect call without `//@ calls f, g;` at the call site.** *Breaks:* `Missing
  'calls' for default behavior` + `Unknown callee, considering non-terminating call` +
  assigns-everything. With `calls`, 16/18 goals proved.
- **H18 — Recursive functions carry `decreases <measure>;`.** Recursion on the entry point does
  not work at all — use a non-recursive wrapper. *Breaks:* `Missing decreases clause on
  recursive function f, call must be unreachable`.

## Integers and arithmetic

- **H19 — Verify with `-wp-rte`, and with `-warn-unsigned-overflow -warn-unsigned-downcast`
  on by default.** *Breaks:* `Missing RTE guards` and a 100% score that means nothing. The one
  supported exception, and what such a run owes the reader, is in `references/hostile-c.md`.
  Never drop a check to turn a run green.
- **H20 — Logic signatures use ACSL `integer`/`real`, never C `int`.** *Breaks:* silently
  unsound lemmas, with no message at all.
- **P21 — One `value_type`/`size_type` typedef pair project-wide**, with matching `*_MAX`
  macros. One set of bound lemmas becomes reusable; mixed `int`/`size_t`/`unsigned` explodes
  into downcast goals. Starting point: `acsl-spec/assets/typedefs.h`.
- **P22 — Unsigned for lengths and indices, with the bound stated**: `requires n <=
  SIZE_TYPE_MAX - 1;`. *Exception:* an index that can go one position past an end — a backward
  scan running off the front — must be signed, bound written `-1 <= e`. Made unsigned it wraps
  at exactly the boundary the invariant exists to describe
  (`acsl-spec/references/loops.md` `## Bounds go on the closed range`).
- **P23 — Never mix signed and unsigned in one expression; no implicit narrowing.**
- **P24 — Floats: `requires \is_finite(x)` on inputs, `ensures \is_finite(\result)` on outputs;
  keep the default `+float`, never `+real`.** Verified: `double` with `\is_finite` proves fully.

## Aliasing and framing

- **H25 — State `\separated` for every pair of pointer ranges that must not overlap.**
  *Breaks:* a postcondition about `a` fails after writing `b`, correctly.
- **P26 — `const` on every read-only pointer parameter.** Justifies `\valid_read` and keeps
  the parameter out of `assigns`.
- **P27 — Prefer `\separated` over `restrict`.** WP does not consume `restrict` as a contract.
- **H28 — `assigns` on every function and every loop, in the default behavior.** *Breaks:* `No
  default assigns clause, using unguarded behavior assigns`.
- **P29 — Pure functions declare `assigns \nothing;`** — the strongest frame, and it makes
  callers trivial.
- **P30 — Stay on the default `-wp-model Typed`.** Every model, `Typed` included, assumes
  separation hypotheses when a function mixes pointer parameters with globals it reads
  (`Memory model hypotheses for function`); `+ref`/`+caveat` add more. `wp.sh`
  passes `-wp-check-memory-model` by default, so callers prove them
  (`frama-c-wp/references/limitations.md` B-12). `Bytes`/`Region`/`Eva` are experimental and
  slow.

## Specification hygiene

- **H31 — No `axiomatic` blocks, no `inductive` predicates.** Recursive `logic`/`predicate`
  plus `lemma` instead: WP does zero consistency checking on axioms.
- **H32 — Run `-wp-smoke-tests` before declaring anything proved.** The only detector of
  vacuous contracts. Verified: `requires n > 0 && n < 0;` proves `\result == 42` for a
  function that returns 0.
- **P33 — Name every clause.** Enables `-wp-prop` targeting, which is how triage works.
- **P34 — `\at(...)` wraps a single simple term**; bind indices with `\let` first.
- **P35 — Prefer `lemma` plus explicit instantiation over deep recursive logic functions.**

## Untrusted input

Rules from parsing length-prefixed input, where every length is attacker-controlled. The
contracts that go with them are in `acsl-spec/references/parsers.md`.

- **P36 — Compare in subtraction form, after the guard that makes the subtraction safe.**
  `if (len - used < need)` once `used <= len` is known, never `if (used + need > len)`, which
  wraps. *Breaks:* an unsigned-overflow goal on the addition that no precondition can
  discharge.
- **P37 — Widen before shifting or multiplying.** `((u32)b[0] << 24)`, `(u64)x * (1ULL << 8)`.
  A byte promotes to `int`, and `b << 24` is a signed overflow for `b >= 0x80`.
- **P38 — Clamp the input that bounds an accumulator.** `if (n > 4) n = 4;` before a loop that
  accumulates 7 bits per byte. The loop invariant can then state the bound
  (`t <= (1 << 7*i) - 1`) instead of fighting an unbounded one.
- **P39 — Assert each step of an arithmetic ladder.** A chain of shifts and adds that packs
  fields into one word proves when each intermediate bound is its own assert
  (`/*@ assert tmp < (1ULL << 14); */`), and stalls as one goal.
- **P40 — Form a pointer only after testing its base.** `buf = base + off;` *after*
  `if (base == NULL) return -1;`. With `base == NULL` and `off != 0` the addition is undefined,
  and so is `base + off` on an empty window, where nothing says `base + off` is inside an
  object. `wp.sh` checks this by default (`-warn-invalid-pointer`, plain `-wp-rte` does not).
  Measured [v]: the unguarded order fails its `pointer_value` goal, the guarded order proves. A
  20k-line parser does this in several functions. The flag also caught
  `acsl-spec/assets/parser.c` forming `base + off` when `len == 0`.
- **P41 — Shared handlers take sub-object pointers, not the whole context.** A handler that
  takes `&ctx->params` rather than `ctx` serves every context type that embeds those params,
  and its `assigns` names exactly the fields it writes.
- **P42 — Zero a struct by assigning a value, not with `memset`.** `*ctx = zero_ctx();`, where
  `zero_ctx` returns a `{ 0 }`-initialised struct by value. `memset` is byte punning (H7). One
  verified parser records that neither `memset` nor a byte loop could be proved against the
  `assigns` clause under `Typed`.
- **P43 — Size tables with a `sizeof` macro, not a `const` count.**
  `#define N (sizeof(t) / sizeof(t[0]))` is a constant every tool sees. A `const u16 n = ...;` is
  invisible to WP under `-wp-no-init-const`, so every loop bounded by it loses its bound.

## Refactoring order for existing code

1. **H12** kill irreducible loops — nothing else runs until this is done
2. **H1** carve out the unverified shell
3. **H6/H7/H8** fix the data shape
4. **H2** contracts on all callees
5. **H28** `assigns` everywhere
6. **H15** loop annotations
7. **H19/H32** turn on RTE and smoke tests
8. functional postconditions last
