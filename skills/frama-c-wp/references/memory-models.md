# Memory models

`-wp-model <selector>[+variant...]`. **The default `Typed` is right for nearly everything.
Do not change it to make a warning go away** — a different model rarely fixes a proof and
several of the variants trade soundness for reach.

## Base models

| Selector | What it is | When |
|---|---|---|
| `Typed` | typed pointers, one memory chunk per C type. **The default.** | almost always |
| `Hoare` | logic variables only, no heap at all | pure scalar functions with no pointers; very fast |
| `Bytes` | low-level byte-addressed model — **experimental** | byte punning, partly. Verified: an `int` written byte by byte through a `char*` and read back as an `int` proves under `Bytes` and times out under `Typed`; reading an `int`'s low byte through an `unsigned char*` times out under both |
| `Region` | based on the Region plug-in — **experimental** | rarely |
| `Eva` | uses Eva's value analysis — **experimental** | rarely |

## Variants

| Variant | Effect |
|---|---|
| `+nocast` | reject pointer casts outright |
| `+cast` | accept unsafe pointer casts. Verified: it does **not** silence `Cast with incompatible pointers types`, and did not help the punning probe |
| `+raw` | no logic variables |
| `+ref` | detect by-reference-style pointers — **injects unproved separation hypotheses** |
| `+nat` / `+int` | natural (unbounded) vs machine integer arithmetic |
| `+real` / `+float` | real vs IEEE floating point |

Default is effectively `Typed+var+int+float`.

## What the models assume

**Separation hypotheses, in every model.** Every memory model, plain `Typed` included, relies
on separation and validity hypotheses it does not prove. Under `Typed` they appear as soon as
a function mixes pointer parameters with globals it reads: a lookup that writes through `out`
and reads a global table is proved assuming `\separated(out, &table[0] + (..))`. WP announces
this: `Memory model hypotheses for function 'f': ...`. Those hypotheses are *assumed*, not
proved, and a caller that breaks one proves anyway [v].

`-wp-check-memory-model`, which `scripts/wp.sh` passes by default, makes them goals at every
call site. The option is marked experimental. WP still prints the warning with the option on,
so `wp.sh` reports `CHECKED` while the option is in force, and a soundness finding when a run
turns it off (`-x -wp-no-check-memory-model`).

**`+ref` and `+caveat`.** They make more proofs go through by assuming more pointers do not
alias, which produces more of these hypotheses. The same flag checks them.

**`+cast`.** Relaxes the model's pointer-cast check. It does not silence the diagnostic and,
verified, does not help the case people reach for it for. Treat pointer punning as
unverifiable rather than as a model-selection problem.

## Integer and float variants

`+nat` makes integers unbounded, which removes overflow reasoning. That is not C semantics —
use it only to isolate whether a failure is arithmetic-related, never for a final result.

`+real` treats `float`/`double` as mathematical reals. Also not C semantics. Keep `+float` and
guard float parameters with `\is_finite`, which was verified to prove cleanly.

Separately, `-wp-weak-int-model` is documented by WP itself as "possibly unsound". Never use it.

## Choosing

```
pure scalar arithmetic, no pointers ....... Hoare      (fast)
everything else ........................... Typed      (default)
byte-level punning ........................ do not verify it; move it to the shell
```

If a proof needs a non-default model, that is a signal the C should change — see
`verifiable-c/references/style.md` and `verifiable-c/references/hostile-c.md`.

## Related flags

| Flag | Use |
|---|---|
| `-wp-check-memory-model` | turn the memory model's separation hypotheses (`Typed` included) into goals at each call site; on by default in `wp.sh` |
| `-wp-ref-vars v,...` | treat named variables as by-reference |
| `-wp-unalias-vars v,...` | assert named variables are not aliased |
| `-wp-volatile` | sound volatile modelling — **on by default, keep it** |
| `-wp-unfold-assigns n` | unfold aggregate `assigns` to depth `n` |
| `-wp-extern-arrays` | invent sizes for `extern T a[]` — an assumption, not a proof |
