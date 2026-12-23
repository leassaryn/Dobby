# Dependency map

Status: Phase 1 deliverable of [the roadmap](roadmap.md). Module-level include edges derived from
`docs/source-inventory.md`; edges are counted per including file.

## Module edges

| From | To | Includes |
| ---- | -- | -------- |
| `api` | `core` | 1 |
| `api` | `support` | 1 |
| `architecture` | `core` | 1 |
| `architecture` | `memory` | 3 |
| `architecture` | `support` | 10 |
| `architecture/arm` | `architecture` | 5 |
| `architecture/arm` | `architecture/common` | 1 |
| `architecture/arm` | `platform_android` | 1 |
| `architecture/arm` | `support` | 3 |
| `architecture/arm64` | `architecture` | 4 |
| `architecture/arm64` | `architecture/common` | 1 |
| `architecture/arm64` | `memory` | 1 |
| `architecture/arm64` | `support` | 3 |
| `architecture/common` | `api` | 1 |
| `architecture/common` | `support` | 1 |
| `backend` | `architecture` | 10 |
| `backend` | `architecture/arm` | 1 |
| `backend` | `architecture/arm64` | 1 |
| `backend` | `architecture/common` | 3 |
| `backend` | `core` | 7 |
| `backend` | `memory` | 5 |
| `backend` | `support` | 29 |
| `core` | `api` | 1 |
| `core` | `architecture/common` | 2 |
| `core` | `backend` | 2 |
| `core` | `memory` | 1 |
| `core` | `platform_android` | 1 |
| `core` | `support` | 7 |
| `memory` | `architecture` | 2 |
| `memory` | `platform_android` | 1 |
| `memory` | `support` | 7 |
| `platform_android` | `memory` | 2 |
| `plugins/bionic_linker_restriction` | `api` | 1 |
| `plugins/bionic_linker_restriction` | `core` | 1 |
| `plugins/bionic_linker_restriction` | `support` | 1 |
| `plugins/linker_load_callback` | `api` | 1 |
| `plugins/linker_load_callback` | `core` | 3 |
| `plugins/linker_load_callback` | `support` | 1 |
| `plugins/symbol_resolver` | `api` | 1 |
| `plugins/symbol_resolver` | `core` | 2 |
| `plugins/symbol_resolver` | `runtime` | 1 |
| `plugins/symbol_resolver` | `support` | 1 |
| `runtime` | `core` | 3 |
| `runtime` | `support` | 3 |
| `support` | `api` | 1 |
| `support` | `core` | 1 |
| `support` | `memory` | 5 |
| `support` | `platform_android` | 1 |

## Module dependency graph

```mermaid
graph LR
  M0["api"]
  M1["architecture"]
  M2["architecture/arm"]
  M3["architecture/arm64"]
  M4["architecture/common"]
  M5["backend"]
  M6["core"]
  M7["memory"]
  M8["platform_android"]
  M9["plugins/bionic_linker_restriction"]
  M10["plugins/linker_load_callback"]
  M11["plugins/symbol_resolver"]
  M12["runtime"]
  M13["support"]
  M0 -->|1| M6
  M0 -->|1| M13
  M1 -->|1| M6
  M1 -->|3| M7
  M1 -->|10| M13
  M2 -->|5| M1
  M2 -->|1| M4
  M2 -->|1| M8
  M2 -->|3| M13
  M3 -->|4| M1
  M3 -->|1| M4
  M3 -->|1| M7
  M3 -->|3| M13
  M4 -->|1| M0
  M4 -->|1| M13
  M5 -->|10| M1
  M5 -->|1| M2
  M5 -->|1| M3
  M5 -->|3| M4
  M5 -->|7| M6
  M5 -->|5| M7
  M5 -->|29| M13
  M6 -->|1| M0
  M6 -->|2| M4
  M6 -->|2| M5
  M6 -->|1| M7
  M6 -->|1| M8
  M6 -->|7| M13
  M7 -->|2| M1
  M7 -->|1| M8
  M7 -->|7| M13
  M8 -->|2| M7
  M9 -->|1| M0
  M9 -->|1| M6
  M9 -->|1| M13
  M10 -->|1| M0
  M10 -->|3| M6
  M10 -->|1| M13
  M11 -->|1| M0
  M11 -->|2| M6
  M11 -->|1| M12
  M11 -->|1| M13
  M12 -->|3| M6
  M12 -->|3| M13
  M13 -->|1| M0
  M13 -->|1| M6
  M13 -->|5| M7
  M13 -->|1| M8
```

## Module strongly connected components

At module granularity the tree is currently **one strongly connected component**:

`api`, `architecture`, `architecture/arm`, `architecture/arm64`, `architecture/common`,
`backend`, `core`, `memory`, `platform_android`, `support`

This is the central Phase 1 finding: the target module names do not yet describe an acyclic
dependency structure. Moving directories without removing the edges below will only rename the
coupling.

## Boundary edges to resolve

| Edge | Concrete include | Concern |
| ---- | ---------------- | ------- |
| `architecture` → `core` | `source/core/modules/assembler/assembler.h` → `source/DobbyError.h` | Architecture code depends on engine error state. Move the error code to a small neutral header or return errors through the caller. |
| `architecture/arm` → `platform_android` | `source/InstructionRelocation/arm/ARMInstructionRelocation.cc` → `source/UserMode/PlatformUtil/ProcessRuntimeUtility.h` | Relocation queries the process module list. Pass the needed range in instead. |
| `memory` → `platform_android` | `source/MemoryAllocator/NearMemoryArena.cc` → `source/UserMode/PlatformUtil/ProcessRuntimeUtility.h` | Near allocation inspects process maps. Either declare this edge allowed or put the query behind a memory-owned interface. |
| `platform_android` → `memory` | `ProcessRuntimeUtility.h`, `UnifiedInterface/platform.h` → `PlatformUnifiedInterface/StdMemory.h` | The platform layer reaches into memory headers; invert with a small platform interface. |
| `support` → `api`, `core`, `memory` | `source/dobby_internal.h` → `dobby.h`, `DobbyError.h`, `StdMemory.h`, `CodePatchTool.h`, `ClearCacheTool.h`, `MemoryArena.h`, `AssemblyCodeBuilder.h` | `dobby_internal.h` is a god-header that aggregates every layer. Split it before moving files. |

Some of these edges may be legitimate (for example memory asking the platform for process maps).
Phase 2 must decide an **allowed-edge matrix**; everything outside it becomes a removal target.

## External dependencies by module

| Module | External | Uses |
| ------ | -------- | ---- |
| `architecture` | `logging` | 2 |
| `architecture` | `xnucxx` | 3 |
| `backend` | `logging` | 1 |
| `memory` | `xnucxx` | 3 |
| `platform_android` | `logging` | 1 |
| `plugins/bionic_linker_restriction` | `logging` | 1 |
| `support` | `logging` | 2 |
| `support` | `xnucxx` | 1 |

Notes:

- `xnucxx` is a real dependency of the memory allocator, assemblers and CPU code; it is not removable without replacement work.
- Platform/bionic dependencies are concentrated in `platform_android`, `memory`, `runtime` and the linker plugin.
- Architecture modules must not gain edges to `backend`, `core` or `platform_android`; these edges are the ones to remove in Phases 4–6.
