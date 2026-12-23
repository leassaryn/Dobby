# Architecture

Status: Phase 2 deliverable of [the roadmap](roadmap.md). This document fixes module
boundaries, dependency direction, ownership and the cross-module contracts the later phases
must implement. It is a design document: the tree described here is the target, not the current
one. Current state comes from [source-inventory.md](source-inventory.md),
[dependency-map.md](dependency-map.md) and [legacy-disposition.md](legacy-disposition.md).

Project owner decisions this document is built on:

- `include/dobby.h` stays as the public C API facade. No exported `Dobby*` symbol is renamed.
- The redesign happens in place in this repository.
- Plugins stay supported but optional; the core builds and runs without them.
- Target layout: `src/` with modules `api`, `core`, `backend`, `architecture/{arm,arm64}`,
  `memory`, `runtime`, `platform/android`, `plugins`, `support`.
- Only Android ARM (`armeabi-v7a`) and ARM64 (`arm64-v8a`) are supported.

## 1. Scope, goals and non-goals

**Scope.** Userspace inline hooking, dynamic binary instrumentation and import patching for
Android processes on ARM and ARM64.

**Goals.**

- One responsibility per module, with a dependency direction that stays acyclic.
- Each architecture backend understandable and testable on its own.
- The public API remains source- and binary-compatible for existing consumers.
- Executable memory, runtime inspection and Android platform integration have explicit
  ownership and failure semantics.
- Every module level testable: unit and emulator tests on the host, integration tests on a device.

**Non-goals.**

- x86, x64, Windows, macOS, iOS, Linux desktop support. Linux is accepted only for local smoke
  tests (`sh tests/build_smoke_test.sh`); the release target is Android.
- A general-purpose assembler or disassembler. The assembler is the subset the hook engine needs
  (see [engine.md](engine.md)).
- Full Thumb-2 IT rewriting, exhaustive ISA validation, or symbolic execution of target code.
- Binary rewriting of whole ELF images. The runtime reads ELF metadata; it does not produce new
  images.
- Kernel-side or cross-process hooking.
- A plugin ABI independent of the public header. Plugins build in-tree against documented
  internal extension points.

## 2. Module responsibilities and ownership

| Module | Owns | Must not own |
| ------ | ---- | ------------ |
| `api` | Exported `Dobby*` entry points, argument and `struct_size`/`api_version` validation, error-code mapping, the compatibility facade over `core` | Instruction encoding, memory protection, registry internals |
| `core` | Hook registry and lifecycle (`prepared -> committed -> retired -> released`), resource accounting, target analysis orchestration, patch coordination, deferred hooks | ARM/ARM64 instruction logic, ELF parsing, `mprotect` |
| `backend` | Inline-replace and DBI strategies, routing selection, trampoline/closure-bridge construction, near-branch routing plugin | Public API policy, architecture register definitions |
| `architecture` | Register context definitions, instruction classification, relocation planning and emission, assemblers/codegen, per-ISA constants and traits | Hook registry, Android linker policy, executable memory |
| `architecture/arm` | ARM and Thumb decode, relocate, emit, IT-block handling, fixups | Any other module |
| `architecture/arm64` | A64 decode, relocate, emit, PC-literal and ADRP handling, BTI/PAC awareness | Any other module |
| `memory` | Executable/data arenas, near-range allocation, page protection, code patch primitives, instruction-cache maintenance, code buffers | Hook policy, symbol resolution |
| `runtime` | ELF image parsing, module tracking and pinning, symbol/build-id resolution, import (PLT/GLOB_DAT) discovery, linker observation, diagnostics and deferred queues where they are runtime state | Instruction relocation, trampoline construction |
| `platform/android` | Process maps, `dl_iterate_phdr`, linker integration without guessed `soinfo` layouts, Android properties, POSIX process primitives | Public API policy, memory arena policy |
| `plugins` | Optional symbol resolver, linker load callback, bionic linker restriction; registration and lifecycle through documented points | Anything the core needs to link |
| `support` | Logging, synchronization, diagnostics primitives, small utilities, error enums that are not API state | Any other internal module |

**Ownership rules.**

1. A module owns its headers. Other modules include only what the matrix in section 3 allows,
   and only headers under a documented subpath.
2. A type lives with the module that owns its invariants. `HookEntry` (today in
   `source/dobby_internal.h`) belongs to `core`; `AssemblyCodeChunk` to `memory`;
   `RegisterContext` to `architecture`.
3. No module reaches into another module's private implementation file. If a behavior is needed,
   the owner exposes it in a header.
4. Architecture-neutral code contains no `#if defined(__arm__)`-style instruction conditionals.
   ISA differences are expressed through backend traits and per-ISA sources.
5. Platform-specific behavior stays in `platform/android` or behind an interface it owns.
6. External code (`external/logging`, `external/xnucxx`, `external/misc-helper`) is wrapped or
   consumed by the lowest module that needs it. `support` owns the logging facade. `xnucxx` is
   currently used by `memory` and `architecture` (see dependency-map); it is quarantined as an
   external dependency until Phase 7 decides its fate.
7. `include/` is owned by `api`. Nothing else adds a public header.

## 3. Allowed-edge matrix

Rows are the including module, columns the included module. `A` = allowed, `-` = forbidden.
Intra-module includes (for example `architecture/arm` -> `architecture/common`) are allowed and
not shown. The matrix is a DAG: `api -> core -> backend -> architecture -> support`,
`core -> memory -> platform/android`, `core -> runtime -> memory/platform/android`,
`plugins -> api/runtime`.

| from \ to | api | core | backend | architecture | memory | runtime | platform/android | plugins | support |
| --------- | --- | ---- | ------- | ------------ | ------ | ------- | ---------------- | ------- | ------- |
| `api` | - | A | - | - | - | - | - | - | - |
| `core` | - | - | A | - | A | A | - | - | A |
| `backend` | - | - | - | A | A | - | - | - | A |
| `architecture` | - | - | - | A | - | - | - | - | A |
| `memory` | - | - | - | - | - | - | A | - | A |
| `runtime` | - | - | - | - | A | - | A | - | A |
| `platform/android` | - | - | - | - | - | - | - | - | A |
| `plugins` | A | - | - | - | - | A | - | - | A |
| `support` | - | - | - | - | - | - | - | - | - |

`api -> core` may pass through `core`-owned headers only; `api` does not include `backend`,
`memory` or `runtime` directly.

### Current edges outside the matrix (removal targets)

From [dependency-map.md](dependency-map.md), these existing edges violate the matrix and are
removal targets. Counts are includes per the dependency map.

| Current edge | Concrete include | Target action |
| ------------ | ---------------- | ------------- |
| `architecture -> core` (1) | `source/core/modules/assembler/assembler.h` -> `source/DobbyError.h` | Move the encoding-error enum to `support` or return errors through the caller. |
| `architecture -> memory` (3) | assemblers/codegen using memory headers | Architecture returns encoded bytes/plans; `backend` or `memory` owns buffers. |
| `architecture/arm -> platform_android` (1) | `ARMInstructionRelocation.cc` -> `ProcessRuntimeUtility.h` | Pass the target mapping range in from the caller. |
| `architecture/arm64 -> memory` (1) | `ARM64InstructionRelocation.cc` -> `NearMemoryArena.h` | Relocation must not know allocation policy; pass layout in. |
| `architecture/common -> api` (1) | `source/InstructionRelocation/InstructionPlan.h` -> `dobby.h` | Define plan-local enums; do not include the public header. |
| `backend -> core` (7) | routing/trampoline headers including `HookLifecycle.h`, `Interceptor.h` | Invert: core calls backend through a backend-owned interface. |
| `core -> api` (1) | core including `dobby.h` | Core uses its own types; only `api` includes the public header. |
| `core -> architecture/common` (2) | `source/TargetAnalysis.cpp` -> `InstructionPlan.h`, `RelocationPolicy.h` | Route analysis through `backend`, which owns the architecture-facing interface. |
| `core -> platform_android` (1) | core including process utility | Move to `runtime` (module queries) or `memory` (maps). |
| `memory -> architecture` (2) | code buffers using architecture headers | Architecture owns code buffers; `memory` owns only pages and patching. |
| `platform_android -> memory` (2) | `ProcessRuntimeUtility.h`, `UnifiedInterface/platform.h` -> `StdMemory.h` | Invert with a small platform interface; platform does not include memory. |
| `runtime -> core` (3) | module import code including `HookLifecycle.h`, `Interceptor.h` | Runtime reports; core performs registration. |
| `plugins -> core` (6) | all three plugins include `source/Interceptor.h` or `HookLifecycle.h` | Plugins use `api` or `runtime` extension points. |
| `support -> api/core/memory/platform` (8) | `source/dobby_internal.h` -> `dobby.h`, `DobbyError.h`, `StdMemory.h`, `CodePatchTool.h`, `ClearCacheTool.h`, `MemoryArena.h`, `AssemblyCodeBuilder.h` | Split the god-header; `support` keeps only neutral headers. |

Declared **allowed** despite being a boundary today: `memory -> platform_android`
(`source/MemoryAllocator/NearMemoryArena.cc` -> `ProcessRuntimeUtility.h`). Near allocation
needs process maps; `memory` may consume a `platform`-owned map-query interface. It must not
include `runtime` or `core`.

The module graph is currently one strongly connected component; the matrix is what breaks it.

## 4. Public API facade policy

- `include/dobby.h` is the only public header and is installed by the packaging step
  (`scripts/build-android.py`). It stays C23/C++23 compatible and includes no internal header.
- Exported symbols are exactly the `Dobby*` family declared there plus the documented legacy
  helpers (`dobby_enable_near_branch_trampoline`, `dobby_register_image_load_callback`,
  `log_*`, `CodePatch`). No exported symbol is renamed. New entry points are added, never
  substituted for old ones.
- The library is built with `-fvisibility=hidden`. Only `api`-owned definitions are marked
  default-visible. Internal symbols never appear in the dynamic symbol table; CI checks this.
- `api` validates inputs and `struct_size`/`api_version`, translates internal results into
  `DobbyError` and fills caller structs. It contains no hooking logic.
- Versioning: `DOBBY_API_VERSION` is bumped only for incompatible struct changes. Fields are
  appended; existing field meanings never change. Input structs are checked field by field
  against `struct_size`; output structs against the caller's capacity.
- Compatibility is enforced by `tests/api_compatibility_test.cc` and
  `tests/public_api_c_test.c` (compile and behavior) plus an exported-symbol snapshot check.

## 5. Hook lifecycle, ownership, thread safety

States (today partly encoded in `HookEntry` and `HookLifecycle.cpp`, `source/dobby_internal.h`):

| State | Meaning | Target bytes | Owned resources |
| ----- | ------- | ------------ | --------------- |
| `prepared` | Trampoline/relay built, target analyzed, nothing patched. `DobbyPrepare` / `DobbyPrepareEx`. | unchanged | origin trampoline chunk, relay (if any), patch plan |
| `committed` | Patch installed by `DobbyCommit` / `DobbyHook` / `DobbyHookEx` / `DobbyInstrument` | replaced | trampoline, relay, registry entry |
| `retired` | `DobbyDestroy` restored the original bytes; metadata and code are kept because calls may still be in flight | restored | retained metadata and arena chunks |
| `released` | `DobbyCollectRetiredHooks` / `DobbyReleaseCodeMemory` after proven quiescence | restored | none; trampoline pointers invalidated |

Ownership:

- `core` owns registry entries and their state machine. A `DobbyHookInfo` returned by
  `DobbyQueryHook` is a snapshot; pointers are borrowed and not lifetime-extended.
- `memory` owns executable page pools and chunks. Retired chunks return to the pool only on
  explicit collection/release, never implicitly.
- The caller owns the replacement function and any userdata. Deferred hooks own their pin on the
  target module until `DobbyCancelDeferredHook`.
- `runtime` owns module handles; a hook keeps the target module loaded for its whole lifetime
  (a documented requirement).

Failure semantics: a failed commit leaves the entry `prepared` (retry or destroy). The same
replacement is idempotent; a different replacement is `DOBBY_ERROR_CONFLICT`. A partial rollback
that cannot restore bytes reports `DOBBY_ERROR_ROLLBACK_FAILED` and keeps ownership for recovery.

Thread safety and reentrancy:

- One management mutex serializes install/commit/remove/import writes. Queries (`DobbyQueryHook`,
  `DobbyGetResourceStats`, `DobbyAnalyzeTarget`) do not block on patching and never mutate the
  registry.
- Last-error state is per thread. Getters do not clear it; successful operations do.
- Patching is not atomic against other threads executing the target. Callers establish
  quiescence. `DobbySetPatchCoordinator` lets the application provide it around live writes.
- Callbacks must not reenter destructive management APIs: DBI handlers, patch coordinator
  callbacks and `DobbyEnumerateHooks` iterators. The enumerator runs without the registry lock so
  it may call read-only APIs.
- DBI handlers run on the instrumented thread inside the closure bridge. They must not throw,
  block on allocation or call management APIs.
- Batch install (`DobbyHookBatch`) is not atomic publication; each patch has its own coordinator
  enter/leave and rollback result.

## 6. ARM vs ARM64 backend traits and register context

`architecture` exposes a traits description per ISA; `backend` is written against it and
contains no ISA conditionals.

| Trait | ARM (`armeabi-v7a`) | ARM64 (`arm64-v8a`) |
| ----- | -------------------- | ------------------- |
| Instruction width | 4 (ARM), 2/4 (Thumb), IT blocks | fixed 4 |
| Execution state | ARM + Thumb; addresses carry the Thumb bit (LSB) | A64 only |
| PC semantics | PC reads as address + 8 (ARM) / + 4 (Thumb, aligned) | PC is the address; no writable PC register |
| Scratch registers | IP (r12), LR (r14) per bridge | X16 (IP0), X17 (IP1) in the closure bridge |
| Branch reach | B/BL +/-16 MB; Thumb-2 B.W +/-16 MB | B/BL +/-128 MB; ADRP +/-4 GB at 4 KB granularity |
| Literal pools | inline; overlapping literals unsupported | PC-literal loads, snapshotted pool |
| Return address | LR register, stack-frame dependent | X30/LR |
| Pointer auth | n/a | PAC sign/authenticate balance required |
| BTI | n/a | landing pad required on BTI-protected targets |
| FP context | not in the public context struct | `q0..q31` when full pack enabled, else `q0..q7` |

**Register-context contract** (`RegisterContext` in `include/dobby.h`):

- The layout is public ABI: ARM64 exposes `general.x[29]`, `sp`, `fp`, `lr`, `floating.q[32]`;
  ARM exposes `general.r[13]`, `sp`, `lr`. Fields are never reordered or removed.
- The backend owns filling it before a DBI handler runs and restoring it afterward. The handler
  may modify it to redirect execution.
- ARM64 X16/X17 are scratch in the closure bridge. A handler must not assume their incoming
  values and must not leave them clobbered if it wants relocated next-hop code to run.
- `FULL_FLOATING_POINT_REGISTER_PACK` controls whether q8-q31 are saved. Handlers must not assume
  they are unless the build enables it.
- Register-effect masks in instruction records are GPR-only and may be zero without meaning "no
  effect" (documented in `InstructionPlan.h` and [engine.md](engine.md)). Flags/SIMD effects are
  not represented.

Decoder/relocator contract: the decoder classifies and validates; the planner
(`RelocationPolicy`) decides span, scratch liveness, BTI, PAC and strictness; the emitter writes
code. These are three responsibilities in `architecture`, not one class.

## 7. Executable-memory and code-patching contract

Owned by `memory`: `MemoryArena`, `NearMemoryArena`, `AssemblyCodeBuilder`, code buffers,
`CodePatchTool` and `ClearCacheTool` (today under `source/MemoryAllocator/`,
`source/PlatformUnifiedInterface/ExecMemory/` and `source/UserMode/ExecMemory/`).

**Ownership.**

- `memory` owns executable and data arenas, their page mappings and their lifetime. Callers
  receive `AssemblyCodeChunk` handles and must not free them directly.
- Pages are retained after a hook is retired until explicit release (`DobbyReleaseCodeMemory`),
  because in-flight frames may still execute trampoline code.
- `backend` owns generated code content; `memory` owns where it lives and when it becomes
  executable.

**Protection changes.**

- All writes to executable mappings go through one primitive that changes protection, writes,
  flushes, restores the original protection, and reports `DOBBY_ERROR_PROTECTION_FAILED` /
  `DOBBY_ERROR_PROTECTION_RESTORE_FAILED`. No module calls `mprotect` directly.
- Writes never span an unmapped page. The primitive checks the range against the current mapping
  first.
- RELRO pages touched by import patching are restored to read-only after the write.
- Staging/trampoline memory is written while writable and published once; the patch coordinator
  is not invoked for it.

**Instruction-cache maintenance.** Required after every code write and before execution:

- ARM64: `DC CVAU` over the range to the point of unification, `DSB ISH`, `IC IVAU` per cache
  line, `DSB ISH`, `ISB`.
- ARMv7: clean D-cache to the point of unification, invalidate I-cache for the range, invalidate
  the branch predictor (`__clear_cache` semantics), then a barrier.
- `ClearCacheTool` is the only implementation point; `platform/android` provides kernel-specific
  details if needed.

**Near-range allocation.**

- `NearMemoryArena` serves trampolines/relays that must be reachable by a direct branch from the
  target: +/-128 MB for ARM64 `B`/`BL`, +/-16 MB for ARM/Thumb `B`/`BL`/`B.W`.
- When near memory is unavailable, the backend falls back to a long route (absolute indirect
  branch or relay chain). `DobbyNearPolicy` (`AUTO`, `REQUIRED`, `DISABLED`) selects the behavior;
  `REQUIRED` fails with `DOBBY_ERROR_NEAR_ALLOCATION_FAILED` instead of falling back.
- Allocation failure is a first-class error. Partial installs must roll back deterministically.
- A cached near page is reused only when its permission matches, its cursor is
  within the requested range, and it still has room. The distance is an unsigned
  difference, so a range above `INTPTR_MAX` stays correct on 32-bit.
- New near pages are probed inside a free gap of the current process memory
  layout with an address hint, and discarded if the kernel places them outside
  the requested range.
- The arena never hands out bytes of a mapping it does not own. When it cannot
  satisfy a request it returns null and `MemoryCodeAllocator` decides between
  the long route and a hard failure.

**Hard invariants.**

1. **16 KB page compatibility (64-bit Android).** Mappings are sized and aligned to the runtime
   page size (`sysconf(_SC_PAGESIZE)`), never a hardcoded 4 KB. The `dobby` target propagates
   `-Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384` to consumers, and
   `scripts/check-elf-alignment.py` verifies produced ELF segments.
2. **ARM64 ADRP granularity stays 4 KB.** The kernel page size does not change instruction-level
   PC-relative addressing granularity. Relocation, literal fixups and near-range checks use 4 KB
   for `ADRP`/`ADR` even on 16 KB-page devices.
3. **BTI landing pads.** If the target is BTI-protected (ELF GNU property or an existing `BTI`
   landing pad), generated entry points start with a valid `BTI c`/`BTI j` landing pad. The
   `needs_bti_prefix` flag in `HookEntry` and the planner's BTI requirement express this.
4. **PAC sign/authenticate balance.** Every relocated `PACI*` is paired with its `AUTI*` in the
   same relocated region, or the relocation is rejected. The planner fails an authentication
   without a preceding sign when balance is required.
5. **Instruction boundaries.** Patch spans end on an instruction boundary; Thumb IT blocks are
   relocated whole; a terminal instruction before the required span is a function boundary and
   fails (`DOBBY_ERROR_FUNCTION_TOO_SHORT`).
6. **No partial visibility.** A published trampoline is fully written and cache-clean before the
   target patch is committed.

## 8. Runtime, ELF, linker, module and symbol boundaries

Owned by `runtime`, with Android specifics in `platform/android`.

- **ELF parsing** (`source/ModuleImport.cpp`, `source/PluginSupport/ElfSymbols.h`,
  `PackedRelocations.h`): read-only parsing of headers, dynamic tables, REL/RELA/RELR/APS2
  packed relocations, symbol/version tables and GNU build IDs. Bounds-checked; no writes.
- **Module tracking** (`Acquire`/`Query`/`Release` handles): pin an already-loaded module by
  image name; never load an absent module. Handles own the pin; `DobbyModuleInfo::path` is valid
  until release.
- **Symbol resolution**: `DobbyResolveModuleAddress` resolves within a pinned module's executable
  segments by symbol, load-bias offset, build id and optional prologue guard.
  `DobbySymbolResolver` searches loaded modules and stays available; the symbol-resolver plugin
  may implement it, but the core path must work when plugins are disabled.
- **Import patching** (`DobbyHookImport*`): find `JUMP_SLOT`/`GLOB_DAT` entries of a pinned
  importing module, compare the expected slot value inside the safe point, patch through the
  `memory` primitive, restore RELRO. Ownership is tracked per slot handle.
- **Linker observation**: image-load callbacks (`DobbyRegisterImageLoadCallback`) are delivered
  through `dl_iterate_phdr` / linker callbacks without writing to guessed `soinfo` layouts.
  Monitoring starts lazily and stops only with an empty callback list.
- **Linker environment** (`runtime/linker_environment`): one cached description of the
  platform's linker, derived from `ro.build.version.sdk`: the path (`/apex` runtime linker from
  Android 10 when present, otherwise `/system/bin`) and whether it is the APEX copy. Private
  `__dl__*` symbol names are tied to the bionic version; each call site resolves its own name
  and reports `DOBBY_ERROR_UNSUPPORTED_FORMAT` instead of assuming a layout. `__loader_*`
  entry points are the stable contract and are what the environment test verifies.
- **Android integration policy**: no direct `soinfo` field access for namespace bypass. The
  bionic-linker-restriction plugin is optional (OFF by default), and namespace bypass is an
  explicit opt-in (`DobbySetLinkerNamespaceBypass`) with documented limits. Process maps come
  from `/proc/self/maps` via `platform/android`.

Boundary rule: `runtime` reports facts (ranges, symbols, slots); `core` decides hook policy;
`memory` performs writes.

## 9. Testing strategy per module level

| Level | Location | Covers | Must not be relied on for |
| ----- | -------- | ------ | ------------------------- |
| Unit | `tests/unit`, `tests/relocation` | support utilities, policy planning, ELF table parsing on fixtures, lifecycle state machine with fakes | real page protection, real linker, real code execution |
| Architecture | `tests/architecture/{arm,arm64}` | decoder, relocation, assembler encodings, IT blocks, literal pools, BTI/PAC planning | Android linker behavior |
| Integration | `tests/integration` | backend routing, trampoline build, symbol resolution against fixtures | device-only kernel features |
| Android (device) | `tests/android` and `tests/*_test.cc` run by `scripts/run-android-tests.py` | real `mmap`/`mprotect`, cache maintenance, PAC/BTI/16 KB, linker callbacks, concurrent install/remove | portability to other ISAs |
| Compatibility | `tests/api_compatibility_test.cc`, `tests/public_api_c_test.c` | public header compile, struct versioning, exported `Dobby*` symbols | hook correctness |
| Benchmark | `-DDOBBY_BUILD_BENCHMARKS=ON` | install/remove cost, trampoline overhead | correctness |

**Emulator harness vs real device.** `tests/relocation/` (capstone>=5, unicorn>=2, python3,
`llvm-mc`, `-DDOBBY_BUILD_RELOCATION_EMULATOR_TESTS=ON`) is the right place for instruction
relocation, ITSTATE, register-effect and encoding oracles, because it executes both the original
and relocated snippets and compares state. It cannot validate page protection, cache coherency,
the Android linker, PAC/BTI hardware behavior or concurrency.

**Must run on a real device:** executable-memory allocation and protection restore,
instruction-cache flush correctness (a stale I-cache shows up only on hardware), near-range
allocation limits, import patching against real bionic relocations, image-load callbacks,
deferred hook polling, PAC/BTI/16 KB paths (gated by `--require-pac`, `--require-bti`,
`--require-16k`), and multi-threaded install/remove stress.

A successful library build is never evidence that relocation or hooking works.

## 10. Current directories to target modules and migration order

| Current path | Target module | Notes |
| ------------ | ------------- | ----- |
| `include/dobby.h` | `api` (public) | Facade stays. |
| `source/ModernAPI.cpp` | `api` | Validation/forwarding only. |
| `source/Interceptor.*`, `HookLifecycle.*`, `DobbyError.*`, `TargetAnalysis.cpp` | `core` | Split orchestration vs routing in Phase 4. |
| `source/InterceptRouting/`, `source/TrampolineBridge/` | `backend` | Routing, trampoline, closure bridge. |
| `source/InstructionRelocation/`, `source/core/arch/`, `source/core/modules/{assembler,codegen}/` | `architecture` (`arm`/`arm64`/`common`) | No core/platform edges after Phase 5. |
| `source/MemoryAllocator/`, `source/PlatformUnifiedInterface/ExecMemory/`, `source/UserMode/ExecMemory/` | `memory` | Arenas, patch, cache. |
| `source/ModuleImport.cpp`, `source/PluginSupport/` | `runtime` | ELF, modules, imports, deferred, diagnostics. |
| `source/UserMode/PlatformUtil/`, `source/UserMode/UnifiedInterface/` | `platform/android` | Maps, POSIX. `UnifiedInterface` is simplify-or-remove. |
| `builtin-plugin/` | `plugins` (or `runtime` if core needs it) | SymbolResolver, LinkerLoadCallback, BionicLinkerRestriction. |
| `external/logging/`, `external/misc-helper/` | `support` | Vendored; keep attribution. |
| `external/xnucxx/` | quarantine | Required today; Phase 7 decision. |
| `source/dobby_internal.h` | split | Must be dissolved before moves. |
| `source/include/` | `support` / per-module | `platform_macro.h` is REWORK. |
| `scripts/` | `tools/` | Only with CI path updates. |
| `example/` | `examples/` | |

**Migration order** (move-only commits first, behavior changes after):

1. Split `source/dobby_internal.h` into per-module headers; keep transitive includes compiling.
2. Introduce CMake object-library boundaries per module (no source moves yet).
3. `support` and `platform/android` (lowest layer, no dependent changes behavior).
4. `memory` (arenas, patch, cache), then `runtime` (ELF/module/symbol/import).
5. `architecture/common`, then `architecture/arm`, then `architecture/arm64`.
6. `backend`, then `core`, then `api`.
7. `plugins` last, after the core builds without them.

Each step keeps both ABIs building and the device test suite passing.

## 11. Exit criteria (Phase 2)

This document is complete when:

- Every target module has a documented responsibility, an owner and a dependency direction
  (sections 2-3).
- The allowed-edge matrix is a DAG and every current edge outside it is listed as a removal
  target with a target action, cross-referenced to [dependency-map.md](dependency-map.md).
- No architecture-specific implementation is allowed into architecture-neutral core
  interfaces: `core` talks to `backend`, not to `architecture`, and `backend` speaks through
  per-ISA traits (section 6).
- Public API and compatibility policy are explicit: `include/dobby.h` stays, no exported symbol
  is renamed, internals stay hidden (section 4).
- Hook lifecycle, ownership, thread-safety and reentrancy expectations are stated (section 5).
- Executable-memory and code-patching contracts, including the 16 KB, BTI, PAC and ADRP
  invariants, are stated (section 7).
- Runtime/linker/module/symbol boundaries and the Android integration policy are stated
  (section 8).
- Testing responsibilities per level, including what requires a real device, are stated
  (section 9).
- Current directories map to target modules and a migration order exists (section 10).

Companion Phase 2 deliverables that this document does not replace: `docs/api-design.md` and
architecture decision records for the significant choices (API compatibility, plugin
optionality, in-place redesign).