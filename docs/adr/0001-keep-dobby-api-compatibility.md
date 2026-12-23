# 0001: Keep Dobby API compatibility

- **Status:** Accepted
- **Date:** 2026-12-23

## Context

`include/dobby.h` is the only public header and the entire compatibility contract for existing
Android consumers. It already exposes a large surface (`DobbyHook`, `DobbyInstrument`, module,
import, deferred-hook, diagnostics and plugin APIs) and uses `struct_size` plus `api_version`
for versioned additions (`DOBBY_API_VERSION 1`). `docs/baseline.md` records the exported-symbol
inventory, and the roadmap (`docs/roadmap.md`, Phase 2) leaves compatibility policy as an open
question. Any redesign of internal modules will move the code behind these symbols.

## Decision

- `include/dobby.h` remains the public facade for the redesign.
- No exported `Dobby*` symbol is renamed or removed as part of the restructuring.
- The API evolves additively: new capabilities arrive as new functions, new enum values, or new
  fields appended to structs that carry `struct_size` and `api_version`.
- Existing fields keep their meaning; a semantic change requires a new struct or a version bump.
- The header stays C-compatible: no C++ types or private includes leak through it.

## Alternatives Considered

- **Freeze the API and fork a new public header.** Rejected: it splits consumers and doubles the
  compatibility surface during the redesign.
- **Break compatibility now, before the internal cleanup.** Rejected: it removes the regression
  signal (compile and exported-symbol tests) exactly when it is most valuable.
- **Rename symbols to match new module names.** Rejected: filename or directory normalization is
  not a reason to rename public identifiers (see `docs/roadmap.md`, migration rules).

## Consequences

- Internal renames must be mapped to unchanged exported symbols (for example via a facade layer in
  the `api` module).
- Compatibility tests (`dobby_api_compatibility_test`, `dobby_public_api_c_test`) become a
  required gate for every structural change.
- New API surface is added deliberately, one versioned struct at a time.

## Trade-offs

- Keeping the facade preserves compatibility but forces an adapter between the legacy symbol names
  and the redesigned internals.
- Additive-only evolution is slower than a clean break, but the cost is paid once instead of by
  every downstream consumer.
