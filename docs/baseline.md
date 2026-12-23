# Project baseline and scope freeze

Status: Phase 0 deliverable of [the roadmap](roadmap.md). Recorded 2026-12-23 against
commit `14cb6be` ("feat: rebuild Dobby for modern Android ARM/ARM64") on a Termux/Android host.

## Supported targets

| Item | Value |
| ---- | ----- |
| Android ABIs | `arm64-v8a`, `armeabi-v7a` (the device also reports legacy `armeabi`) |
| CPU architectures | ARM, ARM64 only. CMake fails for any other processor. |
| Build API level | `android-21` by default (`--api` overrides; tests are built for `android-30`) |
| Runtime API level | Android 10 (API 29) through Android 17 (API 37) are the documented range |
| Baseline runtime | Android API 34, 4 KB pages, BTI=0, PAC=0 (no BTI/PAC/16 KB coverage locally) |
| Host OS | Android userspace (Termux); Linux is for local smoke tests only |

## Toolchain

| Tool | Baseline value |
| ---- | -------------- |
| NDK | `30.0.16248370` (r30) locally; CI pins NDK r29 |
| CMake | `4.5.1` (project minimum `3.22`) |
| Ninja | `4.1.2` (bundled with the Android SDK) |
| C compiler | NDK Clang (host `clang 21.1.8` in Termux) |
| C++ standard | C++23 (`CMAKE_CXX_STANDARD 23`, required) |
| Python | `3.14.10` |

## Build commands and artifacts

```sh
python3 scripts/build-android.py --abi all --configuration Release --library static --tests
python3 scripts/run-android-tests.py --build-root build/android/release/static --local \
    --output build/baseline-test-results.json
```

- Build tree: `build/android/<configuration>/<static|shared>/<abi>/`.
- Packages: `build-output/<configuration>/<static|shared>/android/<abi>/`
  (`libdobby.a` or `libdobby.so`, `dobby.h`, `build.json`, test executables and import fixtures).
- Baseline build: **success for both ABIs** with `--tests`.
- Note: `build-output/release/shared/` contains artifacts from an earlier build; the baseline run
  produced static artifacts only.

## Test baseline

Command: `run-android-tests.py --build-root build/android/release/static --local`
(raw evidence in `build/baseline-test-results.json`, intentionally gitignored).

| ABI | Test | Status |
| --- | ---- | ------ |
| arm64-v8a | `dobby_api_compatibility_test` | passed |
| arm64-v8a | `dobby_public_api_c_test` | passed |
| arm64-v8a | `dobby_hook_safety_test` | passed |
| arm64-v8a | `dobby_linker_callback_test` | passed |
| arm64-v8a | `dobby_modern_api_test` | passed |
| arm64-v8a | `dobby_plugin_api_test` | **failed** (`plugin_api_test.cc:260`) |
| arm64-v8a | `dobby_relocation_policy_test` | passed |
| armeabi-v7a | `dobby_api_compatibility_test` | passed |
| armeabi-v7a | `dobby_public_api_c_test` | passed |
| armeabi-v7a | `dobby_hook_safety_test` | skipped (target not built for this ABI) |
| armeabi-v7a | `dobby_linker_callback_test` | passed |
| armeabi-v7a | `dobby_modern_api_test` | passed |
| armeabi-v7a | `dobby_plugin_api_test` | **failed** (`plugin_api_test.cc:260`) |
| armeabi-v7a | `dobby_relocation_policy_test` | passed |

Known failure: `DobbyResolveModuleAddress(module, &spec, &target) == RS_FAILED` at
`tests/plugin_api_test.cc:260` on both ABIs (the call succeeds where the test expects failure).
This predates the roadmap work and must be resolved or explicitly accepted before Phase 8.

Resolved later: the fixture's first `PT_LOAD` is executable, so the test expectation was wrong;
`tests/plugin_api_test.cc` now asserts the base resolution and an out-of-range rejection instead
(commit `a9fd7e0`). The full on-device suite passes on both ABIs.

Not exercised by the baseline:

- BTI, PAC, 16 KB page paths (the host device reports none of them).
- Instrumentation-based tests, the relocation emulator/oracle tests
  (`DOBBY_BUILD_RELOCATION_EMULATOR_TESTS` needs capstone>=5, unicorn>=2, python3 and `llvm-mc`).
- Benchmarks (`DOBBY_BUILD_BENCHMARKS`) and the host smoke build (`tests/build_smoke_test.sh`).

## Public API inventory

The public surface is the single C header `include/dobby.h` (C23 and C++23 compatible,
`DOBBY_API_VERSION 1`, struct API versioning via `struct_size` + `api_version`).

- Hook lifecycle: `DobbyHook`, `DobbyHookByName`, `DobbyPrepare`, `DobbyCommit`, `DobbyDestroy`,
  `DobbyEnumerateHooks`, `DobbyQueryHook`, `DobbyPrepareEx`, `DobbyHookEx`, `DobbyHookBatch`.
- Instrumentation: `DobbyInstrument`, `DobbyWrap`.
- Target/runtime analysis: `DobbyAnalyzeTarget`, `DobbyGetRuntimeInfo`.
- Modules/symbols: `DobbyAcquireModule`, `DobbyQueryModule`, `DobbyReleaseModule`,
  `DobbyGetModuleBuildId`, `DobbyResolveModuleAddress`, `DobbySymbolResolver`.
- Imports: `DobbyHookImport`, `DobbyHookImportEx`, `DobbyInspectImport`, `DobbyDestroyImport`,
  `DobbyGetImportOriginal`.
- Deferred hooks: `DobbyRegisterDeferredHook`, `DobbyQueryDeferredHook`, `DobbyPollDeferredHooks`,
  `DobbyCancelDeferredHook`.
- Diagnostics/errors: `DobbyGetLastError`, `DobbyGetLastSystemError`, `DobbyGetErrorMessage`,
  `DobbyEnableDiagnostics`, `DobbyReadDiagnostics`, `DobbyGetResourceStats`,
  `DobbyCollectRetiredHooks`, `DobbyReleaseCodeMemory`.
- Plugins/linker: `DobbyRegisterImageLoadCallback`, `DobbyUnregisterImageLoadCallback`,
  `DobbyQueryPluginState`, `DobbyShutdownPlugins`, `DobbySetLinkerNamespaceBypass`.
- Patch coordination: `DobbySetPatchCoordinator`.
- Version: `DobbyBuildVersion`.

Compatibility constraints:

- The API must remain C-compatible; no C++ types or private includes may leak through `dobby.h`.
- Struct inputs/outputs carry `struct_size` and `api_version`; existing fields must not change meaning.
- 64-bit Android consumers must stay 16 KB-page compatible; `dobby` propagates
  `-Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384`.
- ARM64 ADRP keeps 4 KB instruction granularity regardless of kernel page size.
- A failed `DobbyCommit` leaves the hook prepared (retry or `DobbyDestroy`); conflicting
  replacements return `DOBBY_ERROR_CONFLICT`.

## Plugins and examples

| Item | Default | Notes |
| ---- | ------- | ----- |
| `Plugin.SymbolResolver` | ON | `builtin-plugin/SymbolResolver/` |
| `Plugin.LinkerLoadCallback` | ON | `builtin-plugin/LinkerImageLoadCallback/` |
| `Plugin.Android.BionicLinkerRestriction` | OFF | Android only; requires SymbolResolver |
| `DynamicBinaryInstrument` | ON | |
| `NearBranch` | ON | |
| `FullFloatingPointRegisterPack` | ON | |
| Examples | – | `example/main.cc`, `example/android_common_api.cc` |

## Initial ownership classification

- `include/` – public API (KEEP).
- `source/` – engine implementation (KEEP, to be split by responsibility in Phase 2).
- `builtin-plugin/` – optional extensions (KEEP/REWORK per plugin).
- `external/{logging,misc-helper,xnucxx}/` – vendored support; `xnucxx` is used across the
  memory allocator, assemblers and CPU code (KEEP until Phase 7 review).
- `scripts/` – build/test tooling (KEEP; rename to `tools/` only with CI updates).
- `tests/` – regression suites (KEEP).
- `docs/` – documentation (KEEP).
- `example/` – sample consumers (KEEP).

## Open questions

- Is Dobby API compatibility a hard requirement for the successor?
- Is the redesign in-place or a separate successor tree?
- Are plugins in scope?