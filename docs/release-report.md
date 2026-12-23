# Release verification report

Date: 2026-12-23. Commit: the tree at `109dbd5` (BTI landing pad fix and
branch-protection test).

This records what was actually executed for the current tree. It is not a
performance claim and does not replace the dated evidence in
[compatibility.md](compatibility.md). Supported targets and limits are in
[support-matrix.md](support-matrix.md).

## Environment

| Item | Value |
| --- | --- |
| Device | Android API 34, 4 KB pages, BTI=0, PAC=0 |
| NDK | local NDK r30 |
| Build type | Release |
| ABIs | arm64-v8a, armeabi-v7a |

## Builds

| Configuration | arm64-v8a | armeabi-v7a |
| --- | --- | --- |
| Static + device tests | passed | passed |
| Shared + device tests | passed | passed |
| Shared + Prefab packaging | passed | passed |

All Android configurations in the table were rebuilt from clean CMake targets
(`--clean-first`) for this report. Host smoke build
(`tests/build_smoke_test.sh`, ARM64 Linux/Termux): 23 passed, 0 failed.

## Device test suite

`scripts/run-android-tests.py --local`, one run per ABI.

| Build | Runs | Passed | Skipped | Failed |
| --- | --- | --- | --- | --- |
| Static | 26 | 24 | 2 | 0 |
| Shared | 26 | 16 | 10 | 0 |

Both builds skip `dobby_hook_safety_test` and `dobby_branch_protection_test`
on armeabi-v7a (targets built for ARM64 only). Shared also skips the tests that
use internal runtime symbols (`dobby_elf_image_test`, `dobby_elf_symbols_test`,
`dobby_memory_arena_test`, `dobby_linker_environment_test`); the linker
callback test still runs in both builds.

## Branch protection

`dobby_branch_protection_test` is compiled with
`-mbranch-protection=standard`, so the target functions carry real
compiler-generated BTI/PAC prologues. It hooks an explicit-`bti` leaf, a
`PACIASP` non-leaf and a naked `bti c; paciasp` entry, and requires the
public entry, the patched entry and the `original` trampoline to all start
with a landing pad.

This run had no BTI/PAC hardware (see Environment), so natively the
enforcement checks are skipped: the `PROT_BTI` page cases only run when BTI is
reported, and `--require-bti/--require-pac` would fail. All landing-pad and hook
behavior checks still ran and passed.

The same binary under `qemu-aarch64` 11.1.4 with `-cpu max` reports BTI=1 and
PAC=1, and both `PROT_BTI` page cases (explicit `bti c` and implicit
`PACIASP`) passed with `--require-bti --require-pac`. A control target on a
`PROT_BTI` page without a landing pad faults under the same emulator, so the
emulator really enforces BTI and the pass is meaningful:

```sh
qemu-aarch64 -cpu max -L / build/android/release/static/arm64-v8a/dobby_branch_protection_test --require-bti --require-pac
```

On capable hardware, push the static build and run:

```sh
adb push build/android/release/static/arm64-v8a/dobby_branch_protection_test /data/local/tmp/
adb shell /data/local/tmp/dobby_branch_protection_test --require-bti --require-pac
```

## qemu-user run

The same static and shared builds were also run under
`qemu-aarch64`/`qemu-arm` 11.1.4 with `-cpu max` through
`scripts/run-android-tests.py --qemu`. This reports BTI and PAC on ARM64 and
enforces BTI on `PROT_BTI` pages, so the branch-protection hardware cases run.

| Build | Runs | Passed | Skipped | Failed |
| --- | --- | --- | --- | --- |
| Static | 26 | 23 | 2 | 1 |
| Shared | 26 | 15 | 10 | 1 |

The failure is `dobby_hook_safety_test` on arm64-v8a: qemu faults in the
page-boundary case (a hook at the last word before a `PROT_NONE` page), while
the same binary passes on the device. It reproduces with BTI disabled and with
`-cpu cortex-a57`, so it is a qemu-user limitation, not a BTI or Dobby
regression. The armeabi-v7a skips are the ARM64-only targets, as on hardware.

## Optional native ARM64 checks

Built with `-DDOBBY_BUILD_RELOCATION_EMULATOR_TESTS=ON` on the local ARM64
host (capstone 5.0.9, unicorn 2.1.4, python3, llvm-mc).

| Test | Result |
| --- | --- |
| ARM64 relocation vs Unicorn | 480 differential comparisons passed, mutation detected |
| ARM relocation vs Unicorn | Fixed ARM/Thumb fixtures plus generated ITE/ITTTT copies passed |
| Relocation policy oracle vs capstone | 62 fixed, 512 corpus and 79224 fuzzed instructions agree |
| Assembler vs LLVM MC | 6151 encodings agree; invalid operand tests passed |

## Benchmark

`tests/hook_benchmark.cc` (`-DDOBBY_BUILD_BENCHMARKS=ON`), 200000 calls per
sample, median of five samples. These are single-run numbers on this device,
not a comparison with the baseline fork.

| ABI | Plain call (ns) | Hooked, through original (ns) | Instrumented (ns) | prepare+commit+query+destroy (ns) | Near branch |
| --- | --- | --- | --- | --- | --- |
| arm64-v8a | 4.007 | 4.348 | 102.731 | 114097 | 100/100 |
| armeabi-v7a | 4.549 | 14.461 | 99.748 | 267277 | not applicable |

## Gates

| Gate | Result |
| --- | --- |
| Module boundaries (`scripts/check-module-boundaries.py`) | pass, no violations |
| Exported symbols (`scripts/check-public-symbols.py`) | pass for both ABIs |
| 16 KB ELF alignment (`scripts/check-elf-alignment.py`) | pass for arm64-v8a shared: 3 load segments compatible; the checker is ELF64-only, so ARMv7 is out of scope |
| Host smoke test | pass |
| Formatting of touched files (`clang-format --dry-run --Werror`) | clean |

## Not verified here

- BTI/PAC enforcement (hardware unavailable; the test and its
  `--require-*` flags are ready for a capable device) and true 16 KB page
  devices.
- Debug builds and ASan/UBSan locally (CI covers the Debug matrix).
- Benchmarks against the baseline fork.
- Concurrency beyond the registry stress in `dobby_hook_safety_test`.