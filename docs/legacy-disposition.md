# Legacy disposition

Status: Phase 1 deliverable of [the roadmap](roadmap.md). Summarizes the per-file decisions in
[source-inventory.md](source-inventory.md). No component is removed in this phase.

## Summary

| Disposition | Files |
| ----------- | ----- |
| `INVESTIGATE` | 8 |
| `KEEP` | 4 |
| `MOVE` | 96 |
| `REWORK` | 2 |

## Items that are not a plain move

- `builtin-plugin/BionicLinkerRestriction/bionic_linker_restriction.cc` → **INVESTIGATE**: Optional, OFF by default and untested in baseline.
- `builtin-plugin/BionicLinkerRestriction/bionic_linker_restriction.h` → **INVESTIGATE**: Optional, OFF by default and untested in baseline.
- `builtin-plugin/BionicLinkerRestriction/linker_restriction_demo.cc` → **INVESTIGATE**: Optional, OFF by default and untested in baseline.
- `builtin-plugin/LinkerImageLoadCallback/linker_load_callback.cc` → **KEEP**: Default ON and covered by linker_callback_test.
- `builtin-plugin/SymbolResolver/dobby_symbol_resolver.h` → **KEEP**: Required by the public symbol API and linker callback plugin.
- `builtin-plugin/SymbolResolver/elf/dobby_symbol_resolver.cc` → **KEEP**: Required by the public symbol API and linker callback plugin.
- `include/dobby.h` → **KEEP**: Public header stays as the compatibility facade until the API policy is decided.
- `source/InterceptRouting/InterceptRouting.cpp` → **MOVE**: Split between core orchestration and backend routing after Phase 4 audit.
- `source/InterceptRouting/InterceptRouting.h` → **MOVE**: Split between core orchestration and backend routing after Phase 4 audit.
- `source/Interceptor.cpp` → **MOVE**: Split between core orchestration and backend routing after Phase 4 audit.
- `source/UserMode/UnifiedInterface/platform-posix.cc` → **INVESTIGATE**: Roadmap says remove or simplify after dependency audit.
- `source/UserMode/UnifiedInterface/platform.h` → **INVESTIGATE**: Roadmap says remove or simplify after dependency audit.
- `source/UserMode/UnifiedInterface/semaphore.cc` → **INVESTIGATE**: Roadmap says remove or simplify after dependency audit.
- `source/UserMode/UnifiedInterface/semaphore.h` → **INVESTIGATE**: Roadmap says remove or simplify after dependency audit.
- `source/core/modules/emulator/dummy.cc` → **INVESTIGATE**: Only needed for host builds; confirm before keeping.
- `source/include/platform_macro.h` → **REWORK**: Architecture conditionals must shrink as ARM/ARM64 backends are isolated.
- `source/dobby_internal.h` → **REWORK**: God-header that aggregates api, core, memory and platform headers; split per module before moving files.

## Confirmed dependencies before any removal

- `xnucxx` is included by the memory allocator, ARM/ARM64 assemblers and CPU probing. Phase 7 may only remove it with a replacement.
- `source/UserMode/UnifiedInterface/` is a thin POSIX layer used by the memory and runtime code; it is an `INVESTIGATE` candidate for merging, not an immediate removal.
- `source/core/modules/emulator/` is a stub needed for host builds; confirm with a host build before removing.
- `builtin-plugin/BionicLinkerRestriction/` is optional and OFF by default; it has no baseline test.

## Phase 7 update

Removed after the dependency audit (commit `6420283`): `source/UserMode/UnifiedInterface/semaphore.{cc,h}`
(V8 leftover, includes a nonexistent `src/base` path), `source/core/modules/emulator/dummy.cc`
(empty, unreferenced), `architecture/cpu.cc` (include-only) and its x86-only
`architecture/cpu_utils.h`. Nothing references them; the host smoke build and both Android ABIs
still pass.

`external/misc-helper/` (a Windows pthread shim, async logger and variable cache) was removed
later: `CMakeLists.txt` built the static library but never linked it into `dobby`, and no source
referenced its symbols. The remaining vendored libraries (logging, xnucxx) are still used.

## Licensing / attribution watch list

- `external/` (logging, xnucxx) and the relocated instruction decoders are vendored or derived code. Check license headers before deleting or replacing anything in Phase 7.

## Phase 1 findings

- **One module-level SCC.** Every proposed module is mutually reachable today
  (`docs/dependency-map.md`). Directory moves alone will not produce the target architecture.
- **`dobby_internal.h` is the coupling hub.** It includes the public API, the error model, the
  platform layer, executable-memory contracts and the allocator, and most implementation files
  include it. Splitting it is a prerequisite for Phase 4.
- **`architecture` is not isolated.** It reaches `core` (assembler → `DobbyError.h`) and, for ARM,
  `platform_android` (relocation → process module list). `memory` also reaches `platform_android`
  (`NearMemoryArena` → process maps). These are the concrete targets of Phase 5–6.
- **`xnucxx` is required.** It is used by the allocator, assemblers and CPU code; treat it as
  `KEEP` until a replacement exists.
- **No `REMOVE` yet.** Every component has at least one plausible consumer; removal decisions
  belong to Phase 7 after the boundary redesign.
