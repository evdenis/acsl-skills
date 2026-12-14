# Toolchain

## Environment preamble (mandatory)

Nothing works without this: `frama-c` lives in an opam switch or under the prefix of the
binary bundle, and `cvc5` is usually in neither. The wrapper scripts apply it for you — use them rather than typing flags by hand.
To do it in a shell of your own:

```sh
. scripts/env.sh
```

`env.sh` resolves the toolchain in this order:

1. `$FRAMAC_SWITCH` if you set it,
2. otherwise the opam switch that actually contains `frama-c` (current switch preferred),
3. otherwise whatever `frama-c` is already on `PATH` — no opam involved.

It then prepends `$FRAMAC_EXTRA_BIN` (default `~/.local/bin`) so a solver installed outside
opam is visible to Why3. The same variable selects a Frama-C installed from the binary bundle,
which has no switch to name: `FRAMAC_EXTRA_BIN=<prefix>/frama-c/bin:$HOME/.local/bin`. Nothing pins a switch name, so the skillset moves between machines
unchanged; if no `frama-c` can be found it fails loudly rather than half-working.

Current releases need OCaml 5.2 or later; older ones built on OCaml 4.14. An upgrade therefore
usually means a new opam switch, and while the old switch still has `frama-c`, step 2 can pick
it whenever the new switch is not the current one. Set `FRAMAC_SWITCH`, or remove `frama-c`
from the old switch, and check `frama-c -version` after sourcing `env.sh`.

## Versions this was verified against

| Tool | Version |
|---|---|
| Frama-C | 34.0 (Selenium) |
| Why3 | 1.8.2 |
| Alt-Ergo | 2.6.3 |
| CVC4 | 1.8 |
| CVC5 | 1.3.4 |
| Z3 | 5.5.0 |
| Coq | 9.1.1 (plus `why3-coq`, mandatory for `-wp-prover coq`) |

This table is where the verified release is named. The rest of the skillset describes
behaviour, and says so where releases differ.

Coq 9 is the Rocq Prover. Why3 1.8.2 cannot read the version that Coq 9 or CVC5 1.3 print, so
`why3 config detect` writes both into `~/.why3.conf` with `version = ""`. The versions in the
table were entered there by hand:

```
[partial_prover]
name = "Coq"
path = "<switch>/bin/coqtop"
version = "9.1.1"
```

Without that, `-wp-prover coq` stops with `Unknown prover coq`, and CVC5 runs but is missing
from `-wp-list-provers`. Z3 5.5.0 is newer than any version Why3 1.8.2 knows; it is registered
anyway, and runs. The binary bundle of Frama-C embeds a Why3 without the Coq library, so Coq
proofs need more than the bundle (`wp-coq/references/coq-anatomy.md`).

Confirm the provers are visible before trusting a run:

```sh
frama-c -wp-list-provers
```

WP looks for a prover in `~/.why3.conf` and, in current releases, on `PATH` as well
(`-wp-why3-detect`, on by default), so an SMT solver needs no configuration step. A prover
named with `-wp-prover` that is in neither place stops the run: `User Error: Unknown prover
cvc5`. That is why the wrapper scripts, which default to Alt-Ergo, CVC5 and Z3, leave out
whichever of CVC5 and Z3 is not on `PATH` and say so in a `NOTE` line; `-P` names the provers
explicitly. `-wp-list-provers` shows every prover WP can run except one whose version Why3
could not read.

## Canonical flag set

```
-pp-annot -no-unicode
-wp -wp-rte -warn-invalid-pointer -warn-unsigned-overflow -warn-unsigned-downcast
-wp-model Typed -wp-check-memory-model
-wp-split
-wp-timeout 2 -wp-par <cores>
-wp-prover alt-ergo -wp-prover cvc5 -wp-prover z3
-wp-session <dir> -wp-interactive=batch
-wp-report-json <file>
```

Why each one is not optional:

- `-pp-annot` — runs the preprocessor **inside** annotations. Without it, `#include` of a
  shared `.acsl` logic header silently does nothing.
- `-wp-rte` — generates the overflow / validity / division goals. Without it none exist and a
  100% score means nothing.
- `-warn-unsigned-overflow -warn-unsigned-downcast` — RTE skips unsigned checks by default, so
  without these two, unsigned wraparound and narrowing are never checked. On by default; the
  only supported exception is a codebase whose idioms make them false by construction — see
  `verifiable-c/references/hostile-c.md`, which owns that carve-out and the way a reduced
  run has to announce itself.
- `-warn-invalid-pointer` — RTE also skips forming an invalid pointer: `base + off` with
  `base` NULL, a cursor stepped before the start of its array. That is undefined behaviour
  even if the pointer is never read. Measured [v]: forming `base + off` before the NULL test
  proves without the flag and fails with it. One cost has no fix in WP: loading a
  function pointer from memory yields `\null == fp || \valid_function(fp)`, which WP cannot
  prove (`references/limitations.md` A-13). `wp.sh` lists those goals as `ASSUME`, the same
  assumption WP already makes for the call itself. On by default; a codebase that forms
  out-of-object pointers on purpose drops it with `-x -no-warn-invalid-pointer`, and `wp.sh`
  prints `REDUCED`.
- `-wp-model Typed` — the default, and the only fully sound general-purpose model.
- `-wp-check-memory-model` — every model, `Typed` included, assumes separation hypotheses for a
  function mixing pointer parameters with globals. This makes them goals at every call site
  (`references/memory-models.md`). The option is marked experimental.
  `-x -wp-no-check-memory-model` turns it off, and `wp.sh` then reports the hypotheses as a
  soundness finding again.
- `-wp-split` — splits conjunctive goals so a failure points at one clause.
- `-wp-session` — persists the proof cache and any Coq/tactic scripts. Reuse the same dir
  across runs or every iteration re-proves everything.
- `-wp-report-json` — machine-readable status. Branch the loop on this, not on the log text.
- `-wp-par` — prover parallelism. `wp.sh` defaults to `nproc`; a hand-tuned lower value
  measurably loses on a many-core machine. But `nproc` counts SMT threads, so at `nproc` the
  physical cores are oversubscribed, and a goal whose only budget is a timeout proves or not
  depending on machine load; going above `nproc` makes that worse. When results must be
  reproducible, make `-wp-steps` the budget (`## Determinism`).

## Determinism

A timeout is a property of the machine and its load; a step count is a property of the goal.
For a proof that must give the same answer on every run and every machine:

- **Steps are the budget, the timeout is a backstop.** `-wp-steps N` bounds Alt-Ergo
  deterministically. Keep `-wp-timeout` well above the time `N` steps take on a loaded machine,
  or the timeout fires first and the result is load-dependent again. 500000 steps under a
  60 s timeout is a workable starting point.
- **Steps are per prover.** The number means something different to each solver. Calibrate it
  for Alt-Ergo, and do not read CVC5 or Z3 results from a run that set it for Alt-Ergo.
- **One proof run at a time.** Two WP runs side by side each assume they have the machine.
- **Re-check a failure without the cache.** The cache stores `Timeout` results and replays
  them at the same timeout. A goal that failed under load keeps failing from the cache:
  re-check with `-C none` (`wp.sh`) or a fresh session.

## Proof cache

Cache entries live in `<session>/cache/`. Modes for `-wp-cache`:

| Mode | Effect |
|---|---|
| `update` | use cache, run missing goals, write results back (default) |
| `replay` | use cache, run missing goals, **do not** write back |
| `rebuild` | ignore cache, re-prove, overwrite |
| `none` | no cache at all |
| `cleanup` | `update` plus garbage-collect stale entries |
| `offline` | replay from cache only; **never invokes a prover**. A goal not in the cache fails |

`FRAMAC_WP_CACHEDIR` sets a global cache dir outside the session. A prover or Frama-C upgrade
must invalidate the cache; hashing the toolchain version into a stamp file is the usual way to
force that automatically.

**A cache key depends on the analysis context, so populate it the way you will consume it.**
A cache built by one multi-file run misses goals when replayed file by file, and stops missing
them once each file has been proved on its own. Nothing warns you — the misses look exactly
like goals that were never proved.

`offline` is what makes a checkout checkable without provers installed, and it is the only
mode that proves the committed cache is actually complete. Whether to commit it at all is a
judgement call `verifiable-c/references/project-layout.md` owns; if you do, prune it first —
rebuild from the functions you claim as proved and drop every entry that does not record a
proof.

## Session directory layout

```
<session>/
├── cache/                     content-hashed prover results
├── interactive/<goal>.v       hand-written Coq proofs   (-wp-prover coq)
├── script/<goal>.json         WP tactic scripts         (-wp-prover tip)
└── reports/<fn>.json          -wp-report-json baselines, one per function
```

`<goal>` is the proof-obligation id: `lemma_<name>` for a lemma, `typed_<fn>_<clause>` for a
function goal.

## Invoking the scripts

Paths in this skill are relative to the skill's own directory: `scripts/wp.sh`,
`scripts/env.sh`. In Claude Code, `${CLAUDE_SKILL_DIR}` expands to that directory, so
`${CLAUDE_SKILL_DIR}/scripts/wp.sh file.c` works from any working directory.

In a plain shell, resolve the directory holding the skill folders once and reuse it:

```sh
SKILLS=$HOME/.claude/skills            # or <project>/.claude/skills, or a checkout
"$SKILLS/frama-c-wp/scripts/wp.sh" file.c
"$SKILLS/wp-coq/scripts/coq-iter.sh" .wp-session/interactive/<goal>.v
```

Each script resolves its own directory, so it can be called by any path, from any cwd, or
through a symlink.

**Each skill is self-contained, but install the set together.** A skill's own
`references/`, `scripts/` and `assets/` always resolve. Pointers that name another skill
(`verifiable-c/references/hostile-c.md`) assume the five skill folders sit side by side —
which is what copying the whole `skills/` directory gives you.

## Scripts

| Script | Use |
|---|---|
| `scripts/wp.sh` | the standard run: preamble, verified flags, soundness scan. `-S` folds the smoke pass into the same invocation (~20% faster than running both) |
| `scripts/wp-smoke.sh` | the vacuity gate on its own |
| `scripts/wp-goal.sh` | drill into one function or clause; `-r` dumps the raw VC; `-x` takes the same extra flags the failing run used |
| `wp-coq/scripts/coq-iter.sh` | fast headless Coq typecheck |

All take `-I DIR` (repeatable) for annotation includes and `-j N` for prover parallelism.

**Cache defaults differ on purpose.** `wp.sh` uses `-wp-cache update`, and repeat full-file
runs measurably get faster. `wp-goal.sh` uses `-wp-cache none`: for a single function whose
goals are already sub-second, the content-hash lookup costs more than re-proving. Override
either with `-C`.

## Useful one-off options

| Option | Use |
|---|---|
| `-wp-fct f` | only function `f` |
| `-wp-prop=name` | only the clause named `name` (needs named clauses) |
| `-wp-fct-timeout f:30` | per-function timeout |
| `-wp-print` / `-wp-no-qed` | dump the raw VC, unsimplified |
| `-wp-status` | list pending goals only |
| `-wp-smoke-tests` | vacuity gate — see `references/limitations.md` B-5 |
| `-wp-list-provers` | check prover detection |
| `-wp-tactic '?'` / `-wp-auto '?'` | list the registered tactics / strategies |
| `-wp-msg-key prover` | show the exact prover command line |
| `-wp-proof-trace` | keep prover output for valid goals |
| `-wp-no-init-const` | hide `const` initialisers from WP — `references/limitations.md` C-12 |
| `-report` / `-report-csv f` | consolidated status of every property, across plug-ins — `references/eva-wp.md` |
