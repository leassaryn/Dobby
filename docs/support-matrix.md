# Support matrix and limitations

Current targets for this Dobby fork. Dated verification evidence lives in
[compatibility.md](compatibility.md); contracts are in [api.md](api.md) and
[plugins.md](plugins.md).

## Targets

| Item | Supported |
| --- | --- |
| ABIs | `arm64-v8a`, `armeabi-v7a` |
| Architectures | ARM64 (AArch64), ARM (A32/T32) |
| OS | Android (release target); Linux/Termux for smoke tests |
| Minimum Android API | 21 for the library, 30 for the device test suite |
| NDK | r29 in CI, r30 locally |
| C standard | C23-compatible public header |
| C++ standard | C++23 |

x86, x86_64 and non-ARM platforms are out of scope (removed in `14cb6be`).

## Android properties

- 64-bit builds are 16 KB page compatible: the `dobby` target propagates
  `-Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384` to consumers.
  This is a link-time property of the final ELF, not of the APK ZIP.
- ARM64 ADRP page granularity remains 4 KB and is intentionally not changed
  to 16 KB.
- BTI landing pads and PAC signing are supported and preserved by relocation.
  The public entry keeps a landing pad, and the relocated prologue returned as
  the `original` pointer always starts with one (`bti c`), because callers
  reach it through an indirect branch. Devices without BTI/PAC execute those
  instructions as HINTs.

## Known limitations

- The library must keep the target module loaded for the whole hook lifetime.
- A failed `DobbyCommit` leaves the hook prepared: retry the commit or call
  `DobbyDestroy`. The same replacement is idempotent; a conflicting one returns
  `DOBBY_ERROR_CONFLICT`.
- `DobbyReleaseModule` cannot see pointers saved outside the library, so an
  arbitrary external `dlclose` is not intercepted.
- Protection changes and instruction-cache maintenance are verified on real
  devices only; the emulator harness covers relocation, not memory protection.
- BTI/PAC *enforcement* is only observable on hardware that implements it,
  or under `qemu-aarch64 -cpu max` (user mode), which reports BTI and PAC and
  enforces BTI on `PROT_BTI` pages.
- Under qemu-user, `dobby_hook_safety_test` on arm64-v8a fails in the
  page-boundary case (a hook at the last word before a `PROT_NONE` page):
  qemu faults at the end of the mapping where hardware does not. Every other
  test passes under qemu for both ABIs in static and shared builds.
  `dobby_branch_protection_test` checks landing pads in the code Dobby
  produces, and its `PROT_BTI` page case is the part that actually faults
  without a landing pad; pass `--require-bti --require-pac` on such a device
  to turn a missing capability into a failure instead of a skip.
- Concurrency and linker namespace behavior depend on the Android runtime
  version; the test suite runs on the device provided to
  `scripts/run-android-tests.py`.
- x86/x86_64 and Windows/macOS hosts are not supported.

## Verification

```sh
# Both ABIs, Release, static, with device tests
python3 scripts/build-android.py --abi all --configuration Release --library static --tests

# Run on the connected device or locally in Termux
python3 scripts/run-android-tests.py --build-root build/android/release/static --local

# Strict run on BTI/PAC/16 KB hardware
python3 scripts/run-android-tests.py --build-root build/android/release/static \
  --local --require-bti --require-pac --require-16k

# BTI/PAC enforcement without such hardware, via qemu-user-aarch64
qemu-aarch64 -cpu max -L / \
  build/android/release/static/arm64-v8a/dobby_branch_protection_test --require-bti --require-pac

# Shared library plus Prefab packaging
python3 scripts/build-android.py --abi all --configuration Release --library shared --prefab

# Host smoke test
sh tests/build_smoke_test.sh

# Architecture boundaries
python3 scripts/check-module-boundaries.py

# Exported symbols of a shared build
python3 scripts/check-public-symbols.py --ndk "$ANDROID_NDK_HOME" build-output/release/shared/android/arm64-v8a/libdobby.so
```

Optional native ARM64 checks need capstone>=5, unicorn>=2 (pkg-config), llvm-mc and python3:

```sh
# Instruction relocation against an emulator, the policy oracle,
# the ARM fixtures and the LLVM assembler encoding.
cmake -S . -B build/emulator -DCMAKE_BUILD_TYPE=Release \
  -DDOBBY_BUILD_RELOCATION_EMULATOR_TESTS=ON
cmake --build build/emulator --parallel 4
ctest --test-dir build/emulator --output-on-failure
```

The examples and the optional bionic-restriction test are built on request:

```sh
-DDOBBY_BUILD_EXAMPLES=ON -DPlugin.Android.BionicLinkerRestriction=ON
```