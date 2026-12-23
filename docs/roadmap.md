# Dobby Successor --- Architecture & Refactoring Roadmap

> **Status:** Proposed\
> **Scope:** Android userspace, ARM (`armeabi-v7a`) and ARM64 (`arm64-v8a`)\
> **Project type:** Native C/C++ hooking and instrumentation library\
> **Working principle:** Preserve verified behavior first; redesign boundaries and naming incrementally.

## 1. Vision

Build a maintainable successor to Dobby focused exclusively on Android ARM and ARM64.

The successor should:

- Support Android ARM32 and ARM64 only.
- Retain useful Dobby capabilities while removing obsolete or unnecessary portability layers.
- Establish clear boundaries between public API, hook orchestration, architecture-specific code, runtime inspection, executable memory, and Android platform integration.
- Use consistent naming for directories, files, types, functions, and namespaces.
- Be testable at the unit, architecture, and Android integration levels.
- Avoid speculative abstractions: introduce interfaces only where there is a real boundary or multiple implementations.

This is an architectural redesign, not a blind directory rename. Existing behavior must be inventoried and regression-tested before components are moved or removed.

## 2. Proposed architectural principles

1. **Android-first, not platform-agnostic by default.** Keep Android-specific behavior explicit. Reuse POSIX/Linux primitives where appropriate without preserving unused platform layers.
2. **Architecture isolation.** ARM and ARM64 implementations live in separate backends. Architecture-neutral code must not contain scattered instruction-set conditionals.
3. **One responsibility per module.** Decoding, relocation, code generation, executable-memory management, trampoline construction, and hook lifecycle are distinct responsibilities.
4. **Dependency direction is explicit.** Low-level architecture code must not depend on the hook engine or Android runtime.
5. **Public API is small and stable.** Internal implementation details remain private.
6. **No feature removal without evidence.** Every legacy component is classified by usage, dependency, test coverage, and replacement plan.
7. **Test before refactor.** Establish baseline tests before changing behavior or moving implementation.

## 3. Target architecture

```text
Public API
    |
    v
Hook Core ---------------------- Runtime
    |                              |
    v                              v
Hook Backend                    ELF / Linker / Modules
    |
    +----------+----------------+
    |          |                |
    v          v                v
Architecture  Memory         Platform
(ARM/ARM64)   (code pages)   (Android)
    |
    v
Support (logging, synchronization, diagnostics, utilities)
```

### Module responsibilities

| Module | Responsibility | Must not own |
| ------ | -------------- | ------------ |
| `api` | Public entry points, API validation, compatibility facade | Instruction encoding or memory patching internals |
| `core` | Hook lifecycle, registry, orchestration, state transitions | Architecture-specific instruction logic |
| `backend` | Inline-hook strategy, routing, trampoline orchestration | ELF parsing implementation |
| `architecture` | Register context, instruction decoding, relocation, assembler/code emission | Android linker policy or hook registry |
| `memory` | Executable memory allocation, protection changes, cache maintenance, code patch primitives | Hook policy |
| `runtime` | ELF image inspection, symbol resolution, module tracking, linker observation | Instruction relocation |
| `platform/android` | Android-specific process, linker, and system integration | Public API policy |
| `plugins` | Optional extensions that use documented internal/public extension points | Required core functionality |
| `support` | Logging, synchronization, diagnostics, small utilities | High-level hook orchestration |

## 4. Proposed directory layout

This is a target layout, not a requirement to create every file immediately. Add files only when the implementation needs them.

```text
project/
├── AGENTS.md
├── CMakeLists.txt
├── LICENSE
├── README.md
│
├── cmake/
│   ├── ProjectOptions.cmake
│   ├── CompilerOptions.cmake
│   ├── AndroidToolchain.cmake
│   └── Dependencies.cmake
│
├── include/
│   └── project/
│       ├── hook.h
│       ├── interceptor.h
│       ├── module.h
│       ├── symbol.h
│       └── plugin.h
│
├── src/
│   ├── api/
│   ├── core/
│   ├── backend/
│   │   ├── inline_hook/
│   │   ├── trampoline/
│   │   └── routing/
│   ├── architecture/
│   │   ├── arm/
│   │   └── arm64/
│   ├── memory/
│   ├── runtime/
│   │   ├── elf/
│   │   ├── linker/
│   │   ├── module/
│   │   └── symbol/
│   ├── platform/
│   │   └── android/
│   ├── plugins/
│   └── support/
│       ├── diagnostics/
│       ├── logging/
│       ├── synchronization/
│       └── utility/
│
├── tests/
│   ├── unit/
│   ├── integration/
│   ├── android/
│   ├── architecture/
│   │   ├── arm/
│   │   └── arm64/
│   └── benchmarks/
│
├── examples/
│   ├── basic_hook/
│   └── android/
│
├── docs/
│   ├── architecture.md
│   ├── api.md
│   ├── internals.md
│   └── android.md
│
└── tools/
    ├── build_android.py
    └── check_elf_alignment.py
```

### Naming convention

| Element | Convention | Example |
| ------- | ---------- | ------- |
| Directories | `snake_case` | `instruction_relocation/` |
| C++ source | `snake_case.cpp` | `hook_engine.cpp` |
| C++ header | `snake_case.h` | `hook_engine.h` |
| Assembly source | `snake_case.S` | `trampoline.S` |
| Types/classes | `PascalCase` | `HookEngine` |
| Functions/methods | `snake_case` | `install_hook()` |
| Variables | `snake_case` | `target_address` |
| Constants | `UPPER_SNAKE_CASE` | `MAX_PATCH_SIZE` |
| Namespaces | lowercase | `project::architecture` |

Do not repeat architecture names in filenames when the containing directory already identifies the architecture. For example, prefer `src/architecture/arm64/instruction_relocator.cpp` over `ARM64InstructionRelocation.cc`.

Use `.cpp` for C++ implementation files and `.h` for headers consistently. Keep `.S` for preprocessed assembly. Do not rename symbols or public API identifiers merely to satisfy filename conventions.

## 5. Roadmap

### Phase 0 --- Project baseline and scope freeze

**Goal:** Establish what the current Dobby fork actually supports before changing it.

Tasks:

- Record supported Android ABIs: `armeabi-v7a` and `arm64-v8a`.
- Record minimum and maximum tested Android API levels.
- Record compiler, NDK, CMake, and C++ language requirements.
- Capture current build commands and generated artifacts.
- Run existing tests and save baseline results.
- Inventory public API symbols and exported symbols.
- Inventory built-in plugins and examples.
- Identify unsupported or irrelevant architectures/platforms.
- Record known failures, warnings, and untested paths.

Deliverables:

- `docs/baseline.md`
- `docs/feature-inventory.md`
- Baseline build and test logs
- Initial list of compatibility constraints

Exit criteria:

- Both target ABIs have a reproducible baseline build, or known blockers are documented.
- Every existing source directory has an initial ownership classification.

### Phase 1 --- Source and dependency audit

**Goal:** Understand responsibilities and dependencies before defining new boundaries.

Tasks:

- Map each source file to the feature it implements.
- Trace include dependencies and CMake source registration.
- Identify duplicated abstractions and pass-through wrappers.
- Identify global state, initialization order, and lifecycle assumptions.
- Audit memory allocation, page protection, instruction-cache maintenance, and thread-safety behavior.
- Audit ELF parsing, symbol lookup, linker callbacks, and module discovery.
- Classify each component as:
  - `KEEP`: useful and appropriately scoped;
  - `MOVE`: useful but belongs in another module;
  - `REWORK`: useful behavior with problematic implementation or interface;
  - `REMOVE`: unused, obsolete, duplicated, or out of scope;
  - `INVESTIGATE`: insufficient evidence.
- Record dependencies before removing or merging components.

Deliverables:

- `docs/source-inventory.md`
- `docs/dependency-map.md`
- `docs/legacy-disposition.md`

Exit criteria:

- Every production source file has an owner and a disposition.
- No component is marked for removal solely because its name or directory looks outdated.

### Phase 2 --- Architecture and API design

**Goal:** Define module contracts before moving implementation.

Tasks:

- Define public API ownership and exported-symbol policy.
- Define hook lifecycle states and error handling.
- Define interfaces between core, backend, architecture, memory, runtime, and platform.
- Define ARM and ARM64 architecture traits and register-context contracts.
- Define instruction decoder and relocator responsibilities separately.
- Define executable-memory and code-patching contracts.
- Define plugin registration and lifecycle rules, if plugins remain supported.
- Decide whether Dobby API compatibility is required, optional, or intentionally dropped.
- Document thread-safety and reentrancy expectations.

Deliverables:

- `docs/architecture.md`
- `docs/api-design.md`
- Architecture decision records for significant choices

Exit criteria:

- Each module has a documented responsibility and dependency direction.
- No architecture-specific implementation leaks into architecture-neutral core interfaces.
- Public API and compatibility policy are explicit.

### Phase 3 --- Build-system and naming foundation

**Goal:** Make the build system reflect the intended architecture without changing runtime behavior.

Tasks:

- Normalize source and directory naming using the agreed convention.
- Introduce CMake targets or object-library boundaries for logical modules where useful.
- Centralize ABI and Android API configuration.
- Keep ARM and ARM64 source selection explicit.
- Remove dead source registrations only after confirming they are unused.
- Make warning and compiler options consistent.
- Keep generated files and build artifacts outside source directories.
- Verify clean builds from fresh build directories.

Deliverables:

- Updated `CMakeLists.txt` and CMake modules
- Consistent naming across the migrated files
- Reproducible build instructions

Exit criteria:

- Both ABIs build from a clean checkout.
- Source organization and CMake ownership agree.
- No accidental source omission or duplicate compilation.

### Phase 4 --- Core and backend separation

**Goal:** Separate hook orchestration from implementation mechanisms.

Tasks:

- Extract hook lifecycle and registry responsibilities into `core`.
- Keep public API forwarding and validation in `api`.
- Separate inline-hook strategy from trampoline construction.
- Separate routing decisions from low-level code generation.
- Define explicit ownership and cleanup for installed hooks.
- Make failure paths and partial-install rollback deterministic.
- Preserve existing behavior with regression tests.

Deliverables:

- Core module
- Backend module boundaries
- Lifecycle and failure-path tests

Exit criteria:

- Core does not directly encode ARM/ARM64 instructions.
- Backend does not own public API policy.
- Hook install/remove behavior is covered by tests.

### Phase 5 --- ARM and ARM64 isolation

**Goal:** Make each architecture backend independently understandable and testable.

Tasks:

- Separate register definitions and register-context handling.
- Separate instruction decoding from instruction relocation.
- Separate relocation policy from instruction emission.
- Isolate PC-relative and literal-pool handling.
- Isolate branch-range and trampoline placement constraints.
- Keep architecture-specific assembly in its architecture directory.
- Build architecture-level tests using fixed instruction corpora.
- Validate generated encodings against a trusted assembler/disassembler where available.

Deliverables:

- `src/architecture/arm/`
- `src/architecture/arm64/`
- Architecture-specific unit and regression tests

Exit criteria:

- ARM and ARM64 tests run independently.
- Relocation edge cases are covered by reproducible test vectors.
- Architecture code has no Android linker dependency.

### Phase 6 --- Memory and runtime redesign

**Goal:** Clarify the boundary between executable memory and runtime image inspection.

Tasks:

- Consolidate executable-memory allocation and protection operations.
- Define cache synchronization responsibilities for each ABI.
- Separate code allocation from memory-arena policy.
- Audit near-branch allocation constraints and fallback behavior.
- Separate ELF image parsing from symbol-resolution policy.
- Separate module enumeration from linker event observation.
- Make Android linker integration explicit and version-aware.
- Test symbol lookup against real Android shared libraries and controlled fixtures.

Deliverables:

- Memory module
- Runtime ELF, linker, module, and symbol modules
- Memory and runtime integration tests

Exit criteria:

- Memory APIs have explicit ownership, protection, and failure semantics.
- ELF parsing can be tested without installing hooks.
- Runtime behavior is validated on target Android versions.

### Phase 7 --- Plugin and legacy cleanup

**Goal:** Retain useful extensions without allowing plugin complexity to leak into the core.

Tasks:

- Review each existing built-in plugin for actual use cases.
- Decide which capabilities belong in core and which are optional.
- Define plugin lifecycle, registration, error handling, and ownership.
- Remove unused third-party/helper code after dependency verification.
- Remove obsolete cross-platform abstractions.
- Update examples and documentation.
- Check license and attribution requirements before deleting or replacing vendored code.

Deliverables:

- Plugin policy and API documentation
- Reduced legacy code
- Updated examples

Exit criteria:

- Every retained plugin has a defined contract and test.
- Core can build without optional plugins where intended.
- No unresolved dependency on removed legacy components remains.

### Phase 8 --- Hardening, performance, and release

**Goal:** Verify correctness and produce a stable Android release.

Tasks:

- Run clean builds for both ABIs.
- Run unit, architecture, integration, and Android tests.
- Test hook installation and removal under concurrent activity.
- Test error handling for invalid targets, inaccessible memory, and allocation failures.
- Test relocation boundaries and trampoline allocation limits.
- Run benchmarks against the baseline Dobby fork.
- Inspect exported symbols and ELF properties.
- Verify ABI packaging and Android API compatibility.
- Document known limitations and supported environments.
- Tag a release only after all required checks pass.

Deliverables:

- Release candidate
- Test and benchmark report
- Compatibility matrix
- User and developer documentation

Exit criteria:

- Both target ABIs pass the release test matrix.
- No known critical regression remains.
- Public API, limitations, and build requirements are documented.

## 6. Testing strategy

| Test level | What it validates | Suggested location |
| ---------- | ----------------- | ------------------ |
| Unit | Helpers, lifecycle, policies, ELF parsing | `tests/unit/` |
| Architecture | Decoder, relocation, assembler, register context | `tests/architecture/` |
| Integration | Hook backend, trampoline, symbol resolution | `tests/integration/` |
| Android | Real process memory, linker, shared-library behavior | `tests/android/` |
| Compatibility | Public API and exported symbols | `tests/compatibility/` |
| Benchmark | Install/remove overhead and trampoline performance | `tests/benchmarks/` |

Minimum release matrix:

- `armeabi-v7a` build and runtime test.
- `arm64-v8a` build and runtime test.
- Clean CMake configuration.
- Public API compile test.
- Hook install and remove test.
- Original-function/trampoline invocation test.
- ELF symbol lookup test.
- Instruction relocation regression corpus.
- ELF alignment and exported-symbol checks.

Do not treat a successful library build as proof that relocation or runtime hooking is correct.

## 7. Migration rules

- Refactor in small, reviewable steps.
- Prefer move-only commits before behavior-changing commits.
- Preserve a mapping from old paths to new paths.
- Keep tests close to the behavior they validate.
- Do not combine renaming, API redesign, and algorithm changes in one large commit.
- Do not delete a legacy component until all references and build registrations are checked.
- Do not introduce a generic abstraction for a single implementation unless it isolates a meaningful boundary.
- Do not use filename normalization as a reason to rename public symbols.
- Update documentation and CMake references in the same change as a file move.
- Keep the old implementation available in version control for regression comparison.

Suggested commit sequence:

1. `test: establish baseline for arm and arm64`
2. `docs: add source inventory and dependency map`
3. `build: define explicit android abi targets`
4. `refactor: normalize internal source naming`
5. `refactor: isolate public api and hook core`
6. `refactor: separate hook backend components`
7. `refactor: isolate arm architecture backend`
8. `refactor: isolate arm64 architecture backend`
9. `refactor: separate executable memory and runtime`
10. `refactor: simplify android platform integration`
11. `refactor: remove verified obsolete components`
12. `test: add android release regression matrix`

## 8. Initial mapping from the current Dobby tree

This mapping is a starting point. Confirm actual dependencies before moving files.

| Current location/component | Proposed destination |
| -------------------------- | -------------------- |
| `include/dobby.h` | `include/project/` or compatibility API |
| `source/ModernAPI.cpp` | `src/api/` |
| `source/Interceptor.*` | `src/core/` and/or `src/backend/` after responsibility audit |
| `source/HookLifecycle.*` | `src/core/` |
| `source/InterceptRouting/` | `src/backend/routing/` |
| `source/InstructionRelocation/` | `src/architecture/arm/` and `src/architecture/arm64/` |
| `source/MemoryAllocator/` | `src/memory/` |
| `source/TrampolineBridge/` | `src/backend/trampoline/` plus architecture-specific bridge code |
| `source/core/arch/` | `src/architecture/` |
| `source/core/modules/assembler/` | `src/architecture/*/` |
| `source/UserMode/ExecMemory/` | `src/memory/` |
| `source/UserMode/PlatformUtil/` | `src/platform/android/` or `src/runtime/`, based on responsibility |
| `source/UserMode/UnifiedInterface/` | Remove or simplify after dependency audit |
| `source/PluginSupport/` | `src/core/`, `src/runtime/`, or `src/plugins/`, based on responsibility |
| `source/ModuleImport.cpp` | `src/runtime/module/` |
| `builtin-plugin/SymbolResolver/` | `src/runtime/symbol/` or optional plugin, based on API requirements |
| `builtin-plugin/LinkerImageLoadCallback/` | `src/runtime/linker/` |
| `builtin-plugin/BionicLinkerRestriction/` | `src/platform/android/` or optional plugin, based on purpose |
| `external/logging/` | `src/support/logging/` |
| `external/misc-helper/` | `src/support/` after per-file audit |
| `external/xnucxx/` | Remove or retain only if required by verified functionality |
| `scripts/` | `tools/` |
| `example/` | `examples/` |

## 9. Risks and controls

| Risk | Control |
| ---- | ------- |
| Behavior changes hidden inside file moves | Separate move-only and behavior-changing commits |
| Relocation regressions | Fixed instruction corpus and differential tests |
| Trampoline allocation failures | Explicit range tests and allocation-failure tests |
| Android linker differences | Test across documented Android API levels |
| Thread-safety regressions | Lifecycle and concurrent install/remove tests |
| Public API breakage | Exported-symbol and compile compatibility tests |
| Removing required helper code | Dependency audit and clean builds |
| Overengineering | Require a concrete responsibility for each module and abstraction |

## 10. Definition of done

The redesign is complete when:

- The project supports only the declared Android ARM and ARM64 targets.
- Every source file belongs to a clearly defined module.
- Naming conventions are applied consistently.
- Architecture-specific logic is isolated.
- Public API and compatibility policy are documented.
- Core, backend, runtime, memory, and platform responsibilities are separated.
- Both ABIs pass the required test matrix.
- No obsolete component remains without a documented reason.
- Clean builds and release instructions are reproducible.
- Known limitations are documented.

---

## Recommended immediate next step

Do **Phase 0 and Phase 1 only** before moving files.

Start by generating a source inventory that records, for every production source file:

```text
Path:
Current responsibility:
Public or internal:
Direct dependencies:
Architecture-specific:
Android-specific:
Tests covering it:
Disposition: KEEP / MOVE / REWORK / REMOVE / INVESTIGATE
Proposed destination:
Notes:
```

Once this inventory and dependency map exist, finalize the directory layout. This prevents a visually cleaner tree from hiding the same coupling under different names.