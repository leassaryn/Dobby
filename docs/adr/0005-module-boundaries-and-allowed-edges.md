# 0005: Module boundaries and allowed edges

- **Status:** Proposed
- **Date:** 2026-12-23

## Context

`docs/dependency-map.md` derives module-level include edges from the source inventory. At module
granularity the current tree is **one strongly connected component**: `api`, `architecture`,
`architecture/arm`, `architecture/arm64`, `architecture/common`, `backend`, `core`, `memory`,
`platform_android` and `support` are mutually reachable. Concrete boundary violations include
`architecture` -> `core` (assembler to `DobbyError.h`), `architecture/arm` -> `platform_android`
(relocation to process module list), `memory` <-> `platform_android`, and the
`support` -> `api`/`core`/`memory` god-header `dobby_internal.h`.

## Decision

Target modules: `api`, `core`, `backend`, `architecture/{arm,arm64}`, `memory`, `runtime`,
`platform/android`, `plugins`, `support`. The allowed-edge matrix below is the dependency
contract; any edge outside it is a removal target.

| From \ To | api | core | backend | architecture | memory | runtime | platform | plugins | support |
| --------- | --- | ---- | ------- | ------------ | ------ | ------- | -------- | ------- | ------- |
| api       | -   | yes  | -       | -            | -      | -       | -        | -       | -       |
| core      | -   | -    | yes     | -            | yes    | yes     | -        | -       | yes     |
| backend   | -   | -    | -       | yes          | yes    | -       | -        | -       | yes     |
| architecture | - | -   | -       | yes (common) | -      | -       | -        | -       | yes     |
| memory    | -   | -    | -       | -            | -      | -       | yes      | -       | yes     |
| runtime   | -   | -    | -       | -            | yes    | -       | yes      | -       | yes     |
| platform  | -   | -    | -       | -            | -      | -       | -        | -       | yes     |
| plugins   | yes | -    | -       | -            | -      | yes     | -        | -       | yes     |
| support   | -   | -    | -       | -            | -      | -       | -        | -       | -       |

Rules that follow from the matrix:

- `architecture` never depends on `core`, `backend`, `memory` or `platform`.
- `platform` is a leaf beyond `support`; `memory` may query it through a memory-owned interface.
- `support` is a leaf utility layer: no edge to `api`, `core` or `memory` (split
  `dobby_internal.h`).
- Plugins depend on `api` and `runtime`; the core never depends on plugins.
- The graph must be acyclic at module granularity.

## Alternatives Considered

- **Keep the current edges and only rename directories.** Rejected: it renames the coupling
  without changing it.
- **Forbid all cross-module includes.** Rejected: some edges (memory to platform, core to api) are
  legitimate.
- **Allow cycles if each pair is documented.** Rejected: it defeats independent testing.

## Consequences

- `dobby_internal.h` must be split before files move.
- Each edge in the boundary table is either implemented through an interface or removed.
- A dependency check can later fail CI when an edge outside the matrix appears.

## Trade-offs

- The matrix adds interface layers (for example a platform query owned by memory), which is extra
  code for a single target, but it makes modules independently testable.
- Exact placement of a few edges (memory <-> platform) may need revision as Phase 5-6 proceeds;
  that is why this ADR is Proposed.
