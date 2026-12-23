# 0006: Move only before behavior

- **Status:** Proposed
- **Date:** 2026-12-23

## Context

The redesign must relocate many files (the inventory lists 96 `MOVE` files) while preserving
hooking behavior that is only partly covered by tests. Mixing a directory move with an algorithm or
API change makes regressions hard to attribute and impossible to bisect.

## Decision

- Structural changes (moves, renames, CMake registration updates) are committed separately from
  behavior changes.
- A move-only commit may update includes, build files and documentation references, and nothing
  else.
- Between steps, build both ABIs and run the device test suite:
  `python3 scripts/build-android.py --abi all --tests` and
  `python3 scripts/run-android-tests.py --build-root build/android/release/static --local`.
- A behavior change starts only after the move-only tree is green or its known failures are
  unchanged from `docs/baseline.md`.

## Alternatives Considered

- **One combined refactor commit per module.** Rejected: it hides behavior changes inside churn.
- **Behavior-first, move later.** Rejected: changes land in code that is about to move, causing
  duplicate work and conflicts.
- **Mechanical move with no build in between.** Rejected: an unbuilt rename can silently drop a
  source from CMake.

## Consequences

- The history alternates between move-only and behavior commits, each independently revertible.
- CMake source lists are updated in the same commit as each move.
- Baseline failures (currently `dobby_plugin_api_test`) are tracked so a step is judged against a
  known state, not an assumed clean one.

## Trade-offs

- More, smaller commits and repeated full test runs cost time.
- Some steps are artificially split, but the split is what makes each regression attributable.
