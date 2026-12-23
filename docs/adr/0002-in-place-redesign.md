# 0002: Redesign in place

- **Status:** Accepted
- **Date:** 2026-12-23

## Context

The current fork already builds for both target ABIs and passes most of its device test suite
(`docs/baseline.md`). `docs/roadmap.md` describes a phased redesign of module boundaries, not a
rewrite of hooking behavior. A separate successor tree would duplicate build, test and CI work and
would drift from the original while it is developed.

## Decision

The redesign happens in this repository, in the same tree and history, as a sequence of gradual,
independently verified steps. Each phase in `docs/roadmap.md` produces a working tree: the build
succeeds for both ABIs and the device tests run before the next step begins.

## Alternatives Considered

- **Separate successor repository or a fresh `src2/` tree.** Rejected: it doubles maintenance,
  loses the regression baseline, and makes every comparison a manual diff.
- **One large rewrite branch merged at the end.** Rejected: it hides behavior changes inside
  structural churn and makes bisection impossible.
- **Leave the structure as is and only fix bugs.** Rejected: `docs/dependency-map.md` shows the
  module graph is a single SCC, so the coupling itself causes the defects being fixed.

## Consequences

- Every phase must leave a buildable, testable tree.
- The git history is the migration record; old paths stay recoverable without a parallel tree.
- Documentation (`docs/baseline.md`, `source-inventory.md`, `dependency-map.md`) is updated as
  part of each step.

## Trade-offs

- In-place work means temporary inconsistency while a module is half-moved; this is controlled by
  small commits and the move-before-behavior rule (ADR 0006).
- There is no clean-room freedom: legacy quirks are inherited and must be explicitly removed.
