# Release verification report

Date: 2026-12-23. Commit: the tree after the Phase 7 cleanup (`a20a11c`..`67858e2`).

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
| Static | 24 | 23 | 1 | 0 |
| Shared | 24 | 15 | 9 | 0 |

Static skips `dobby_hook_safety_test` on armeabi-v7a (target built for ARM64
only). Shared skips the tests that use internal runtime symbols
(`dobby_elf_image_test`, `dobby_elf_symbols_test`, `dobby_memory_arena_test`,
`dobby_linker_environment_test`) and the ARM64-only safety test; the linker
callback test still runs in both builds.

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

- BTI/PAC enforcement and true 16 KB page devices (hardware unavailable).
- Debug builds and ASan/UBSan locally (CI covers the Debug matrix).
- Benchmarks against the baseline fork.
- Concurrency beyond the registry stress in `dobby_hook_safety_test`.