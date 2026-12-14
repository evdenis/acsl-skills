# EVA then WP: an optional method, not the default

This skillset proves with WP alone, RTE included (`-wp-rte`), and that is what the
`acsl-verify` "Done" list measures. Frama-C also supports a second method for absence of
runtime errors: run Eva's abstract interpretation from an entry point, and leave WP only the
properties Eva could not settle. This page says when that is the better tool, how to run it,
and what the result does and does not mean. The worked example is `assets/eva-harness.c`
driving `acsl-spec/assets/parser.c`.

## Where it stands

WP assumes the code is free of runtime errors and leaves establishing that to another
plug-in: RTE, whose guards WP then proves (`-wp-rte`), or Eva. The two are alternatives.
Plug-ins share results through property statuses: WP skips a property another plug-in has
already validated, and a property WP proved under a hypothesis Eva proved counts as fully
valid. Two limits come with that. The combination is sound only on constructs every plug-in
involved understands, and Eva's verdicts hold only for the contexts its entry point creates.

Eva then WP is a supported method, but not the default, and not a practice to apply
everywhere.

## Choosing

| | Eva then WP | WP alone (`-wp-rte`) |
|---|---|---|
| Guarantee | for the calls the harness makes | for every caller meeting the `requires`: modular |
| Annotation cost | low: Eva needs no invariants | every RTE goal needs contract and invariant support |
| Const tables, function-pointer targets | Eva reads the initialisers | `-wp-init-const` puts every initialiser in every VC; `\valid_function` is unprovable |
| UB checked by default | adds uninitialised reads, dangling pointers, function-pointer validity | none of those (`-rte-initialized=f` is per function) |
| Re-running | whole program, from the entry point | per function, incrementally |
| Tuning | Eva precision (`loop unroll`, slevel) | prover budget only |
| Reporting | consolidated report (`-report-csv`) | `Proved goals: n / m` plus the `wp.sh` gates |

A codebase proved this way does not, as a rule, prove under WP alone. Put the same sources
through `scripts/wp.sh` and the goals left unproved are exactly the facts Eva had been
carrying: table contents, function-pointer targets, and contracts weaker than the code
(below). That remainder measures how far the contracts carry on their own.

Choose Eva then WP for **RTE-freeness of a large existing codebase with a clear entry point**,
where writing WP-grade contracts for every function is not affordable. Choose WP alone for
libraries whose callers you do not control, for functional correctness, and for new code.

The two do not substitute for each other in either direction. On `acsl-spec/assets/parser.c`,
whose contracts are written for WP, Eva alone leaves alarms on loop invariants, postconditions
and the unsigned subtractions they protect, and WP closes all of them [v]. The other way
round, Eva proves the one goal WP alone must assume there: the `\valid_function` of the
function pointer loaded in `dispatch`.

## The pipeline

Apply the environment preamble first (`. scripts/env.sh`), then:

```sh
frama-c *.c -pp-annot -warn-invalid-pointer -warn-unsigned-overflow -warn-unsigned-downcast \
  -rte -then -eva -then -wp -wp-no-init-const -wp-check-memory-model \
  -then -report-csv report.csv
```

- **`-rte` first**, so every function carries its guards, including code Eva never reaches.
  Eva then evaluates them. `-rte-use-eva-results`, on by default, does not apply here: it
  makes an RTE run that comes *after* Eva skip the functions Eva analysed. Keep the same kernel
  checks `wp.sh` uses: `-warn-invalid-pointer`, and the unsigned checks on by default
  (`verifiable-c/references/hostile-c.md`).
- **WP last.** It sees only what Eva left `Maybe`.
- **`-wp-no-init-const`** keeps large const tables out of every VC. Eva still reads them, which
  is the point. WP can then use a table fact only once an `assert` has stated it (the bridge
  below).
- **Eva precision lives in the source**: `loop unroll N;` on the loop that needs it, with `N`
  tied to the table-size macro. Never use a `-eva-slevel-function f:N` list in the build file:
  it has to be raised by hand every time a table grows, while a `loop unroll` tied to the size
  macro follows the table. WP ignores `loop unroll`.

## The harness

The entry point is code like any other, kept in-tree under `#ifdef __FRAMAC__`. Starting point:
`assets/eva-harness.c`.

- **One block per exported function**, each with its own inputs, so every function is analysed
  in its most general context and not only where its siblings happen to call it.
- **One input generator.** `Frama_C_make_unknown` for contents, `Frama_C_unsigned_int_interval`
  for lengths, and `Frama_C_nondet` to choose between NULL and a real buffer. Give the generator
  a contract, or WP knows nothing about its outputs at the calls in `main`. Leave its body to
  Eva with `-wp-skip-fct`, since the `(char *)` cast is a WP problem only.
- **Intervals match the `requires`.** A function that requires `year <= 9999` gets
  `Frama_C_unsigned_int_interval(0, 9999)`; a wider interval only produces false alarms.
- **`ret |= f(...)`** keeps every call live.
- **Check coverage.** A function reached only through a function-pointer table, never by a
  block of its own, gets RTE verdicts for the contexts its table's callers produce and no
  others. Give it a block.
- **State the input domain** when reporting: the maximum buffer size, which pointers can be
  NULL, and which configuration macros were set.

Eva is non-relational, so harness facts that relate two variables come from WP. `off <= len`
after `off = Frama_C_unsigned_int_interval(0, len)` is an Eva alarm and a one-line WP proof. Let
WP see `main`.

## Making Eva's facts usable by WP

- **The bridge.** A fact only Eva can establish goes in an `assert` placed where WP needs it.
  Eva proves the assert, and WP then uses it as a hypothesis. The canonical case is an indirect
  call through a table:

  ```c
  /*@ assert cur->parse \in { parse_a, parse_b, parse_c }; */   // Eva: reads the table
  /*@ calls parse_a, parse_b, parse_c; */                       // WP: checks each contract
  ret = cur->parse(buf, len);
  ```

  Eva proves the `\in`. A WP-only run cannot, because under `-wp-no-init-const` the target set
  is invisible to WP.
- **`\initialized` in `ensures`.** Eva alarms on reading a caller's local that a callee filled
  in, such as `eaten` after `parse(..., &eaten)`. That alarm becomes a WP goal, and WP proves
  it only from `ensures \result == 0 ==> \initialized(eaten);` in the callee [v]. WP propagates
  the status of a copied value: `*tag = buf[0]` is initialised only if `buf[0]` was. So
  `\initialized(tag)` also needs the input bytes `\initialized`.

## What the result means, and how to report it

- **Report the consolidated status, not WP's count.** `-report-csv` gives one row per property.
  "Done" for this method means every project property is `Valid`. Rows under `FRAMAC_SHARE` are
  the libc and builtin stubs, which are assumed by design. WP's `Proved goals: n / n` hides
  everything Eva settled.
- **Call it what it is**: "RTE-free for the harness's inputs, by Eva then WP". It is not done
  under the `acsl-verify` list, which asks for 100% under WP alone. To measure how far the
  contracts carry on their own, run `scripts/wp.sh` on the same files and report both numbers.
- **Contracts that hold only inside the harness.** A function that requires
  `p == \null || \valid(p)` and then writes `*p` without testing it proves under Eva when the
  harness always passes `&local`. As a contract for any other caller it is wrong, and a
  postcondition such as `ensures (p == \null) ==> \result < 0;` on it is false. If the
  contracts are meant to be reused, apply the nullability rule in
  `acsl-spec/references/parsers.md`.
- **Switched-off checks are part of the result.** `-eva-warn-undefined-pointer-comparison
  none` silences Eva's `\pointer_comparable` alarms on NULL tests, which WP cannot use
  (Frama-C BTS 2206). It also removes a class of checks: name it in the report, as `wp.sh -U`
  does for the unsigned checks.
- **Constructs one plug-in mishandles.** Eva handles unions; WP's Typed model flags union
  access as `might be unsound` (`references/limitations.md` B-1). An assert that reads a field
  through the wrong union member still proves when both members happen to start with the same
  fields, because Eva models memory byte by byte. Nothing in the result points at the typo.

## Using Eva as a complement to a WP-only proof

Eva can also run alongside a WP-alone proof without replacing any of it. Run it from a harness
to cover the undefined behaviour `-wp-rte` never generates goals for: reads of uninitialised
memory, dangling pointers to dead locals, and calls through invalid function pointers. The WP
result stays modular, and Eva's alarms are a separate list to clear, bounded by the harness like
any Eva verdict.
