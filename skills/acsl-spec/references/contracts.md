# Function contracts

The skeleton is in `assets/contract.h` and in the `acsl-spec` skill body. This file is the
part that is not obvious: what omission means, what WP enforces, and where `assigns` bites.

## Clause order

`requires` · `terminates` · `decreases` · `exits` · `assigns` · `ensures` · `behavior`s ·
`complete`/`disjoint`.

Keep to it: this order parses on every release, and how much of it is enforced depends on the
release. All of them reject a `requires` that follows any other clause — `Wrong order of clause
in contract: requires after assigns.` [v] Older ones also reject `terminates` or `decreases`
after `assigns`, `ensures` or `exits`, with the same fatal error; current ones accept those
anywhere after the `requires` [v]. Inside a `behavior`, `terminates` and `decreases` are
rejected on every release, and current releases reject a named behavior with no clause at all:
`Empty named behavior is not allowed.` [v]

Contract on the **prototype in the header**, loop annotations in the `.c`. That is how WP
reads it modularly across a call boundary.

## What omission means

Every omitted clause takes a default. For `terminates` and `exits` the default is what an
ordinary function wants, so leave them out. For `assigns` it is the worst possible one.

| Clause | If you omit it |
|---|---|
| `assigns` | **everything may change.** Not `\nothing`. Callers learn nothing, and every caller goal after the call fails. A body-less prototype instead gets one guessed from its signature, with an `annot:missing-spec` warning [v]. |
| `terminates` | `\true` (`\false` on a `_Noreturn` function), proved by WP as if written: a loop without `loop variant`, a call that may not return, or recursion without `decreases` fails it [v]. Write `terminates <cond>;` only for a function that may not return. |
| `exits` | `\false`, proved as if written: a reachable `exit()` fails it [v]. Write `exits <cond>;` only for a function that may exit. |
| `decreases` on a recursive function | `Missing decreases clause on recursive function f, call must be unreachable` — recursion cannot be proved |
| `requires` | `\true`: the function must work for *every* input, including null pointers and extreme values |

On a declaration whose body is not in the run (a stub, an `extern`), the default `terminates`
and `exits` are assumptions, and the kernel says so: `annot:missing-spec ... Neither code nor
explicit exits and terminates for function f`. Write them on such a declaration. It states the
assumption, and keeps `annot:missing-spec` for real problems
(`verifiable-c/references/project-layout.md`).

## Naming every clause

`requires valid:`, `ensures sorted:`, `loop invariant bound:`. A **functional requirement**,
not style: `-wp-prop=bound` is how you re-run one goal out of a hundred during triage, and an
unnamed clause cannot be isolated.

Reuse one label vocabulary project-wide so `-wp-prop` targets predictably: `valid`, `sep`,
`bound`, `result`, `upper`, `lower`, `increasing`, `reorder`, `max`, `capacity`, `storage`,
`equal`, `unchanged`.

## assigns

The forms are **alternatives**, not lines to combine:

```c
assigns \nothing;              // pure function - excludes every other assigns clause
assigns a[0..n-1];             // a slice - ACSL has no half-open form
assigns s->data \from data;    // with a dependency
assigns \result \from a[0..n-1];
```

- **`\nothing` cannot be mixed with a real location.** `assigns \nothing; assigns \result
  \from s;` is rejected: "Mixing \nothing and a real location". For a pure function computing
  a result from its inputs, `assigns \result \from s;` alone is the whole clause; `\nothing`
  is for a function whose result depends on nothing.
- `assigns` tracks **values that may change**, not memory touched. A loop doing `a[i] = a[i];`
  is legitimately `assigns \nothing;`.
- `\union` works in `assigns`. `\inter` does not — write the explicit range.
- Put `assigns` in the **default behavior**. Per-behavior `assigns` is poorly handled by WP
  and triggers `No default assigns clause, using unguarded behavior assigns`. Repeat it inside
  a behavior only as a refinement, never as the only occurrence.
- `extern` declarations and library stubs need `assigns` too, or every call to them destroys
  the caller's knowledge.

## Nullable pointers

`requires p == \null || \valid(p);` accepts NULL, so the body must test `p` before every use.
A body that writes `*p` unconditionally needs `requires \valid(p);`, and a postcondition such
as `ensures (p == \null) ==> \result < 0;` is then a false promise. The mismatch proves only
when every caller in scope happens to pass a valid pointer, so it surfaces late, as soon as
the function is reused (`references/parsers.md` `## Nullability`).

For a range, `buf == \null || \valid_read(buf + (0 .. len - 1))` is equivalent to the longer
`(len > 0 && buf != \null) ==> \valid_read(...)`: when `len == 0` the range is empty and
valid anyway.

## Behaviors

- `assumes` must constrain the **pre-state** only.
- Behaviour-independent facts go in the top-level `ensures`, before the split.
- Close with `complete behaviors; disjoint behaviors;` whenever the cases are exhaustive and
  mutually exclusive — both become proof obligations that catch a mis-split.

## Termination and recursion

```c
terminates n >= 0;      // conditional; omit it for an ordinary function (default \true)
decreases  n;           // recursive: integer measure, >= 0, strictly decreasing
decreases  n, k;        // lexicographic
```

Recursion needs only the `decreases`; the default `terminates \true` already asks for it.
Verified, 12/13 goals on a factorial, the miss being a genuine overflow; writing `terminates
\true` as well yields the same goals [v]. Recursion on the entry point does not work at all;
use a non-recursive wrapper.

## Calls through function pointers

```c
//@ calls inc, inc2;
r = f(x);
```

Without it WP assumes the callee may be anything, including this function, and `assigns`
collapses. With it, 16/18 goals proved. When the pointer comes from a table, also state the
target set as a goal, `//@ assert fp \in {inc, inc2};`, which WP proves from a `const`
initialiser (`references/parsers.md`).

`\valid_function` is **not** implemented in WP, so WP never proves "this is a real function
pointer". `wp.sh` lists the goals that need it as `ASSUME`. Record that as an assumption, or
have Eva discharge it (`frama-c-wp/references/eva-wp.md`).

## Integer bounds

With `-wp-rte` and the two unsigned checks on by default, arithmetic generates goals. State
the bounds you rely on, or they become unprovable obligations:

```c
requires n <= SIZE_TYPE_MAX - 1;      // so i++ cannot wrap
```

Logic signatures always use ACSL `integer`/`real`, never C `int` — `logic int f(...)` carries
C wraparound into the logic and is silently unsound.
