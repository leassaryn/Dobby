# Refactor status

Living record of the in-place redesign. Design intent lives in `docs/architecture.md`,
decisions in `docs/adr/`, and the plan in `docs/roadmap.md`.

## Completed

| Step | Commit |
| --- | --- |
| Phase 0-2 documentation (baseline, inventory, architecture, API design, ADRs) | `6872fa9` |
| Move-only layout into `src/<module>/` | `f177b4b` |
| snake_case internal filenames | `ad93e3e` |
| Per-module OBJECT libraries and `cmake/Architecture.cmake` | `235ed25` |
| Split the `dobby_internal.h` god header; add `core/hook_types.h` | `8512fc2` |
| Diagnostics interface moved to `support/diagnostics.h` | `62f1a14` |
| Shared memory types moved to `support/memory_types.h` | `d70ae4d` |
| ARM relocation bounded by the origin chunk (no process map lookup) | `5e4d779` |
| Code buffers moved under `architecture/` | `30d88df` |
| Assembly code builder moved under `architecture/` | `966948d` |
| Unused patcher include removed | `27181f1` |
| `HookRouting` interface; core no longer includes backend | `152c27f` |
| Fixed instruction corpora for ARM/ARM64 decoding | `cf85d50` |

Every step was verified with a Release/static build for both ABIs and the on-device
suite compared with `docs/baseline.md` (no status changes). The host smoke test
(`sh tests/build_smoke_test.sh`) also passes.

## Current module edges

Includes between modules under `src/` at the time of writing:

```
api          -> core, support
architecture -> memory, support
backend      -> architecture, core, memory, support
core         -> architecture, memory, runtime, support
memory       -> platform, runtime, support
platform     -> support
plugins      -> core, runtime, support
runtime      -> core, support
```

`core -> backend` is gone. Cycles that remain are
`architecture -> memory -> runtime -> core -> architecture` and
`backend -> core -> ...`.

## Known open items

- `architecture -> memory`: relocators allocate executable chunks and the
  assembly builder allocates from `MemoryArena`. The fix is an allocator
  interface owned by `architecture` and implemented by `memory`.
- `backend -> core` / `runtime -> core` / `plugins -> core`: these use hook
  lifecycle and interceptor contracts. Either move the shared contracts to a
  neutral header or record the edges as accepted in ADR-0005.
- `memory -> runtime`: near allocation reads the process memory layout.
- `dobby_plugin_api_test` still fails at `tests/plugin_api_test.cc:260` exactly as
  in the baseline; it is not caused by the refactor.