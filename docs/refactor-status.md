# Refactor status

Living record of the in-place redesign. Design intent lives in `docs/architecture.md`,
decisions in `docs/adr/`, and the plan in `docs/roadmap.md`.

## Completed

| Step | Commit |
| --- | --- |
| Phase 0-2 documentation (baseline, inventory, architecture, API design, ADRs) | `6872fa9` |
| Move-only layout into `src/<module>/` | `f177b4b` |
| snake_case internal filenames | `ad93e3e` |
| Per-module OBJECT libraries and `cmake/Architecture.cmake` | `235ed25` |
| Split the `dobby_internal.h` god header; add `core/hook_types.h` | `8512fc2` |
| Diagnostics interface moved to `support/diagnostics.h` | `62f1a14` |
| Shared memory types moved to `support/memory_types.h` | `d70ae4d` |
| ARM relocation bounded by the origin chunk (no process map lookup) | `5e4d779` |
| Code buffers moved under `architecture/` | `30d88df` |
| Assembly code builder moved under `architecture/` | `966948d` |
| Unused patcher include removed | `27181f1` |
| `HookRouting` interface; core no longer includes backend | `152c27f` |
| Fixed instruction corpora for ARM/ARM64 decoding | `cf85d50` |
| Memory chunk shared through `support/memory_types.h` | `fc91218` |
| `CodeAllocator` contract; architecture no longer includes memory | `ab3c25c` |
| Code-memory accounting implemented in memory | `93e9603` |
| Process maps moved to the platform layer | `06cf599` |
| Module boundary gate in CI | `15527fc` |
| ELF image parsing extracted and unit-tested | `8d24f56` |
| Dead legacy helpers removed | `6420283` |
| Exported-symbol gate in CI | `89284a3` |
| Cache maintenance scoped to ARM/ARM64 | `3d87cee` |
| Directory names normalized and nesting flattened | `d3331d1` |
| Uninitialized-variable fixes | `ca32850` |
| Dead code, unused members and 64-bit MOV analysis fix | `dee8c9a` |
| Modern C++ policy and M1 (code buffer vocabulary, label RAII) | see `docs/modern-cpp.md` |
| M2 (routing buffers, relay chunks, hook entry/route lifecycle RAII) | `d9b4741` |
| M3 (spans, string views and optional in the runtime layer) | `590ebbb` |
| M4 (constexpr shift helpers, enum class conversions) | `adc71a8` |
| M5 (curated warning set, clang-tidy, nullptr sweep, virtual `CodeBufferBase` destructor) | `84dcf8f` |
| Cache maintenance consolidated in `memory/exec_memory` | `79cf543` |
| C++26 detection header and `DOBBY_ASSUME` groundwork | `9676977` |
| Dynamic symbol lookup through GNU/SysV hash tables | `3c0bc24` |
| Version-aware dynamic symbol lookup (`DT_VERDEF`) | `6d52bfb` |
| ELF image parsing separated from symbol resolution | `3b78dc1` |
| Real Android library symbol-lookup test | `62c6786` |
| Module release decoupled from linker event sources | `a8cb07b` |
| `NearMemoryArena` made independent of `MemoryArena` | `97c1449` |
| Near-branch arithmetic audit and arena integration test | `9c8a1ee` |
| Linker environment centralized and version-checked | `4671de1` |
| Non-Android platform branches removed from the runtime | `60e1efa` |
| Public header restricted to ARM and ARM64 | `6acc670` |
| Unused `misc-helper` vendored library removed | `3c62739` |
| Examples rebuilt against the current API | `2221c7b` |
| Plugin policy table and bionic-restriction contract test | `59e8507` |
| Optional relocation emulator tests repaired and run | `a20a11c` |
| Shared test build fixed and benchmarked | `67858e2` |
| Decorative comment separators removed | `fb18629` |
| Relocated prologue BTI landing pad and branch-protection test | `109dbd5` |
| qemu-user run of the whole suite (`--qemu`) | `72c5b55` |

Every step was verified with a Release/static build for both ABIs and the on-device
suite compared with `docs/baseline.md` (no status changes). The host smoke test
(`sh tests/build_smoke_test.sh`) also passes.

## Current module edges

Includes between modules under `src/` at the time of writing:

```
api          -> core, support
architecture -> support
backend      -> architecture, core, memory, support
core         -> architecture, platform, support
memory       -> platform, support
platform     -> support
plugins      -> core, runtime, support
runtime      -> core, support
```

The graph is now acyclic at module granularity. `architecture` depends only on
`support` and its own subdirectories, and `core` no longer includes `backend`,
`memory` or `runtime`.

## Known open items

- `backend -> core`, `runtime -> core`, `plugins -> core`: these use hook
  lifecycle and interceptor contracts. The graph is acyclic, so ADR-0005 now
  records them as allowed; a future step can still narrow them.
- `core -> architecture`: target analysis uses the shared instruction plan and
  relocation policy. That is deliberate until the policy moves behind a core-owned
  interface.
- The baseline `dobby_plugin_api_test` failure is resolved (`a9fd7e0`): the fixture's
  first load segment is executable, so the test now asserts the base resolution and an
  out-of-range rejection.
- The optional emulator test targets (`DOBBY_BUILD_RELOCATION_EMULATOR_TESTS`)
  build and pass on a native ARM64 host with capstone 5.0.9, unicorn 2.1.4,
  llvm-mc and python3 (`a20a11c`).
- The local device reports BTI=0 and PAC=0, so enforcement is checked under
  `qemu-aarch64 -cpu max` (BTI and PAC reported, BTI enforced on `PROT_BTI`
  pages) or on capable hardware. `dobby_branch_protection_test` covers real
  compiler-generated prologues and the `PROT_BTI` page path, and accepts
  `--require-bti/--require-pac` as a hard gate.
- Under qemu-user, `dobby_hook_safety_test` on arm64-v8a faults in its page-boundary
  case; the same binary passes on the device. It reproduces with BTI disabled and
  with `-cpu cortex-a57`, so it is an emulator limitation, not a Dobby regression.
- Supported targets and limitations are recorded in `docs/support-matrix.md`.