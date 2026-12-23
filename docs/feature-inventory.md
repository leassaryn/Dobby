# Feature inventory

Status: Phase 0 deliverable of [the roadmap](roadmap.md). Describes what the fork actually
implements today (commit `14cb6be`), not what the roadmap plans.

| Feature | Where implemented | Public surface | Tests | Status |
| ------- | ----------------- | -------------- | ----- | ------ |
| Inline hook (ARM/ARM64) | `source/Interceptor.*`, `source/InterceptRouting/Routing/FunctionInlineReplace/` | `DobbyHook`, `DobbyHookByName` | `modern_api_test`, `api_compatibility_test`, `hook_safety_test` | Working |
| Prepared/committed hook lifecycle | `source/HookLifecycle.*` | `DobbyPrepare`, `DobbyCommit`, `DobbyDestroy`, `DobbyQueryHook` | `modern_api_test` | Working |
| Extended options (near policy, kind) | `source/ModernAPI.cpp` | `DobbyPrepareEx`, `DobbyHookEx`, `DobbyHookBatch` | `modern_api_test` | Working |
| Dynamic binary instrumentation | `source/InterceptRouting/Routing/DynamicBinaryInstrument/`, closure bridges | `DobbyInstrument` | – | Built; not exercised by baseline |
| Function wrapper | `source/InterceptRouting/Routing/FunctionInlineReplace/`? | `DobbyWrap` | – | Built; x86-era FunctionWrapper sources removed |
| Near-branch trampoline | `source/InterceptRouting/RoutingPlugin/NearBranchTrampoline/`, `source/MemoryAllocator/NearMemoryArena.*` | internal | – | Working, default ON |
| Instruction relocation ARM | `source/InstructionRelocation/arm/` | internal | `tests/relocation/arm_emulator_test.cc` | Working |
| Instruction relocation ARM64 | `source/InstructionRelocation/arm64/`, `InstructionPlan.h` | internal | `arm64_emulator_test.cc`, `arm64_corpus.h` | Working |
| Relocation policy planner | `source/InstructionRelocation/RelocationPolicy.h` | internal | `policy_test.cc`, `policy_oracle_test.cc` | Working |
| Trampoline generation | `source/TrampolineBridge/Trampoline/{arm,arm64}/` | internal | – | Working |
| Closure trampoline / bridge | `source/TrampolineBridge/ClosureTrampolineBridge/{arm,arm64}/`, `common-bridge-handler.cc` | internal (DBI) | – | Working |
| Executable memory / code patch | `source/MemoryAllocator/`, `source/UserMode/ExecMemory/`, `source/PlatformUnifiedInterface/` | internal | `modern_api_test` (mprotect wrap) | Working |
| Import hooking | `source/ModuleImport.cpp`, `source/PluginSupport/PackedRelocations.h` | `DobbyHookImport*`, `DobbyInspectImport`, `DobbyDestroyImport` | `modern_api_test` (REL/RELR fixtures) | Working |
| Module query / build-id | `source/ModuleImport.cpp`, `source/PluginSupport/ElfSymbols.h` | `DobbyAcquireModule`, `DobbyQueryModule`, `DobbyResolveModuleAddress`, `DobbyGetModuleBuildId` | `plugin_api_test` | Covered; the old base-offset failure was a wrong test expectation (`a9fd7e0`) |
| Symbol resolution | `builtin-plugin/SymbolResolver/` | `DobbySymbolResolver` | `api_compatibility_test` | Working |
| Linker image-load callbacks | `builtin-plugin/LinkerImageLoadCallback/` | `DobbyRegisterImageLoadCallback`, `DobbyUnregisterImageLoadCallback` | `linker_callback_test` | Working |
| Bionic linker restriction bypass | `builtin-plugin/BionicLinkerRestriction/` | `DobbySetLinkerNamespaceBypass` | – | Optional (OFF), untested |
| Deferred hooks | `source/PluginSupport/DeferredHooks.cpp` | `DobbyRegisterDeferredHook`, `DobbyQueryDeferredHook`, `DobbyPollDeferredHooks`, `DobbyCancelDeferredHook` | `modern_api_test` | Working |
| Diagnostics / error model | `source/DobbyError.*`, `source/PluginSupport/Diagnostics.cpp` | `DobbyGetLastError`, `DobbyEnableDiagnostics`, `DobbyReadDiagnostics` | `modern_api_test` | Working |
| Resource lifecycle (retire/release) | `source/HookLifecycle.*` | `DobbyGetResourceStats`, `DobbyCollectRetiredHooks`, `DobbyReleaseCodeMemory` | `modern_api_test` | Working |
| Target analysis / routing | `source/TargetAnalysis.cpp` | `DobbyAnalyzeTarget` | `modern_api_test` | Working |
| Patch coordination | `source/TypeAnalysis`/`Interceptor` integration | `DobbySetPatchCoordinator` | `modern_api_test` | Working |
| Runtime feature probing | `source/core/arch/Cpu*`, `source/include/platform_macro.h` | `DobbyGetRuntimeInfo` | `api_compatibility_test` | Working |
| Plugin state management | `source/PluginSupport/`, `source/dobby.cpp` | `DobbyQueryPluginState`, `DobbyShutdownPlugins` | `plugin_api_test` | Working |
| Android build/packaging | `scripts/build-android.py`, CMake Prefab output | build tooling | `tests/android_builder_test.py` | Working |
| ELF alignment check | `scripts/check-elf-alignment.py` | build tooling | `tests/elf_alignment_test.py` | Working |
| On-device test runner | `scripts/run-android-tests.py` | build tooling | – | Working |
| Host smoke test | `tests/build_smoke_test.sh`, `tests/core_smoke_test.cc` | build tooling | – | Not in baseline |
| Benchmarks | `tests/hook_benchmark.cc` | – | – | Optional (OFF) |

## Out of scope today

- x86 / x86-64 (removed in `14cb6be`).
- iOS, macOS, Windows and other non-Android platforms (docs may still mention them).
- MIPS.