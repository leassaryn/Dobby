# Release verification report

Date: 2026-12-23. Commit: the tree after the module-boundary work.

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

Host smoke build (`tests/build_smoke_test.sh`, ARM64 Linux/Termux): 23 passed,
0 failed.

## Device test suite

`scripts/run-android-tests.py --local`, one run per ABI.

| Build | Runs | Passed | Skipped | Failed |
| --- | --- | --- | --- | --- |
| Static | 18 | 17 | 1 | 0 |
| Shared | 18 | 15 | 3 | 0 |

Skipped: `dobby_hook_safety_test` on armeabi-v7a (target built for ARM64 only),
and `dobby_elf_image_test` in the shared build (internal runtime symbols are not
part of the shared ABI).

## Gates

| Gate | Result |
| --- | --- |
| Module boundaries (`scripts/check-module-boundaries.py`) | pass, no violations |
| Exported symbols (`scripts/check-public-symbols.py`) | pass for both ABIs, 58 symbols each (47 public + 11 allowlisted) |
| 16 KB ELF alignment (`scripts/check-elf-alignment.py`) | pass for arm64-v8a shared: 3 load segments compatible; the checker is ELF64-only, so ARMv7 is out of scope |
| Host smoke test | pass |
| Formatting of touched files (`clang-format --dry-run --Werror`) | clean |

## Not verified here

- BTI/PAC enforcement and true 16 KB page devices (hardware unavailable).
- Debug builds and ASan/UBSan locally (CI covers the Debug matrix).
- Benchmarks against the baseline fork.
- Concurrency beyond the registry stress in `dobby_hook_safety_test`.