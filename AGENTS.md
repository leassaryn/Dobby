# AGENTS.md

Dobby for Android: an Android-focused fork of the Dobby runtime hooking framework.
C++23/C23, CMake 3.22+, targets arm64-v8a and armeabi-v7a (ARM/ARM64 only).
Android is the release target; Linux/Termux is only for local smoke tests.

## Layout

- `include/dobby.h` - the only public header (C23 and C++23 compatible). Everything else is private.
- `src/api/`, `src/core/` - public entry points, hook lifecycle/registry and engine state
  (`ModernAPI.cpp`, `dobby.cpp`, `Interceptor.cpp`, `HookLifecycle.cpp`, `DobbyError.cpp`,
  `TargetAnalysis.cpp`).
- `src/backend/{routing,trampoline}/` - inline/DBI routing, routing plugins, trampolines and
  closure bridges.
- `src/architecture/{arm,arm64,common}/` - per-ISA relocation, assemblers, codegen, register/CPU
  metadata; shared instruction plans and relocation policy in `common/`.
- `src/memory/` - executable memory arenas, code buffers, code patching and cache maintenance.
- `src/runtime/` - module import, process maps, deferred hooks, diagnostics and ELF helpers.
- `src/platform/android/` - POSIX/bionic platform layer.
- `src/support/` - internal headers and macros.
- `src/plugins/` - SymbolResolver, LinkerImageLoadCallback, BionicLinkerRestriction.
- `external/` - vendored deps (logging, xnucxx, misc-helper). Do not edit casually.
- `docs/` - hand-written markdown (api.md, engine.md, plugins.md, build-documentation.md) rendered by index.html.
- The root CMakeLists lists sources explicitly per architecture; new files must be added there.

## Build

Preferred entry point (runs CMake + NDK + packaging + ELF checks):

```sh
python3 scripts/build-android.py --abi all --prefab
python3 scripts/build-android.py --abi arm64-v8a --configuration Release --library shared --tests --api 30
```

- `--ndk` defaults to `ANDROID_NDK_HOME` / `ANDROID_NDK_ROOT`. Local NDK is under `~/android-sdk/ndk/`.
  CI pins NDK r29; the local install may be newer (r30). API 30 for tests, 21 for release.
- Outputs: build in `build/android/<configuration>/<static|shared>/<abi>/`,
  packages in `build-output/<configuration>/<static|shared>/android/<abi>/`. Both are gitignored.
- ABI aliases: `arm64`/`aarch64` -> arm64-v8a, `armv7`/`arm` -> armeabi-v7a. `--abi all` is always all four.
- Direct CMake is documented in `docs/build-documentation.md`; always pass the NDK toolchain file,
  `-DANDROID_ABI`, `-DANDROID_PLATFORM`, `-DANDROID_STL=c++_static` and use one build dir per ABI.
- Host smoke test: `sh tests/build_smoke_test.sh` (builds host `build/libdobby.a`, then `tests/core_smoke_test.cc`).
- Clean generated trees: `python3 scripts/clean-build.py --dry-run` then without `--dry-run`.
  `build-workspace/*.sh` are thin compatibility wrappers around the Python scripts.

## Tests

- Runtime tests need an Android device. Building them does not run them.
  `python3 scripts/run-android-tests.py --build-root build/android/release/static --local` (Termux)
  or `--serial <adb-serial>`. JSON evidence goes to `--output`.
- Feature gates: `--require-16k --require-bti --require-pac` fail when the device lacks the capability;
  without them unsupported tests are reported skipped.
- `-DDOBBY_BUILD_TESTS=ON` adds the device test targets; CTest only works where the Android
  executables can execute.
- `-DDOBBY_BUILD_RELOCATION_EMULATOR_TESTS=ON` requires a native ARM64 static build plus
  capstone>=5, unicorn>=2 (pkg-config), python3 and `llvm-mc`.
- `-DDOBBY_BUILD_BENCHMARKS=ON` builds the on-device benchmark.
- The legacy C++11 `tests/InstructionRelocation/` project has been removed; `tests/relocation/` is the
  supported emulator harness.

## Build options (root CMakeLists)

- Default ON: `NearBranch`, `DynamicBinaryInstrument`, `FullFloatingPointRegisterPack`,
  `Plugin.SymbolResolver`, `Plugin.LinkerLoadCallback`.
- Default OFF: `DOBBY_GENERATE_SHARED` (static by default), `DOBBY_DEBUG`, `EnableObfuscation`,
  `Plugin.Android.BionicLinkerRestriction`, `DOBBY_BUILD_TESTS`, `DOBBY_BUILD_BENCHMARKS`,
  `DOBBY_BUILD_RELOCATION_EMULATOR_TESTS`.
- Undefined/Debug build type turns debug logging ON.
- `Plugin.Android.BionicLinkerRestriction` needs `Plugin.SymbolResolver` and Android only;
  `Plugin.LinkerLoadCallback` also needs `Plugin.SymbolResolver`. These set `DOBBY_HAS_*` macros.

## Gotchas

- 64-bit Android targets must stay 16 KB page compatible. The `dobby` target propagates
  `-Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384` to consumers. Verify with
  `python3 scripts/check-elf-alignment.py <elf files>`; this is not an APK-ZIP or runtime check.
  ARM64 ADRP granularity stays 4 KB and must not be changed to 16 KB.
- A failed `DobbyCommit` leaves the hook prepared: retry commit or `DobbyDestroy`.
  Same replacement is idempotent; a conflicting replacement returns `DOBBY_ERROR_CONFLICT`.
  Keep the target module loaded for the whole hook lifetime.
- Public API must stay C-compatible; do not leak C++ types or private includes through `include/dobby.h`.
- Formatting: `.clang-format` (LLVM base, 2-space indent, 120 columns, no short single-line functions).

## CI

`.github/workflows/android-build.yml` builds all ABIs x Debug/Release x static/shared and runs the
builder/ELF Python tests. `android-device-tests.yml` is manual and needs a self-hosted
`android-device` runner with adb and a device. `android-release.yml` runs on `v*` tags.
