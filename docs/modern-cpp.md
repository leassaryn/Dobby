# Modern C++ policy and plan

Date: 2026-12-23. Scope: the C++ inside the library. The public header,
[`include/dobby.h`](../include/dobby.h), is a C interface and is covered by
[compatibility.md](compatibility.md), not by this document.

## Why C++23 is the baseline, not C++26

The library targets Android ARM/ARM64 built with the NDK (documented minimum:
NDK r26; CI pins r29; local validation uses r30). A language standard is only
usable if the oldest supported toolchain accepts it, so C++26 cannot be
required yet: NDK r26 ships an older Clang and libc++ without the C++26
language and library surface.

The tree therefore keeps `CMAKE_CXX_STANDARD 23` / `CMAKE_C_STANDARD 23`.
C++26 features may be adopted only behind feature-test macros
(`__cpp_*`, `__cpp_lib_*`) with a C++23 fallback, and never in a public header.
When the minimum NDK is raised, the baseline can move in one commit with the
build matrix as evidence.

## What the current toolchain provides

Probed on 2026-12-23 with NDK r30 (Clang 21, libc++ 210000) by compiling small
translation units for `aarch64-linux-android21`:

| Facility | Status |
| --- | --- |
| C++20: concepts, ranges, `span`, `bit_cast`, `source_location`, `<bit>` | available |
| C++23 library: `expected`, `mdspan`, `format`, `print`, `ranges` algorithms | available |
| C++23 library: `generator`, `stacktrace` | header missing in this NDK |
| C++26 library: `inplace_vector`, `execution` (senders) | missing / stub |
| C++26 language: pack indexing, `#embed`, attributes such as `[[assume]]` | accepted by Clang 21 |
| `<execution>` parallel algorithms | header exists, libc++ has no parallel backends |

So the practical ceiling today is "C++23 everywhere, a few C++26 language
features optionally". Library facilities that are missing must not be assumed.

## Rules for choosing features

The code is a runtime hooking library: it runs inside other people's Android
processes, patches executable memory, and has a C ABI. A feature is adopted
only if it makes ownership or intent clearer without adding runtime cost or
toolchain requirements.

Adopt:

- `std::unique_ptr` with custom deleters for every owned resource (RAII).
- `std::span` for internal `(pointer, length)` pairs instead of raw pairs.
- `std::string_view` for read-only names and paths.
- `std::optional` for lookups that may fail without an error code.
- `std::bit_cast` and `std::byte` for instruction words and byte buffers.
- `std::array` for fixed-size tables; `std::ranges` algorithms outside hot paths.
- `[[nodiscard]]`, `[[maybe_unused]]`, `[[fallthrough]]`, `enum class` for new
  enums, `constexpr`/`consteval` for encoders, `std::to_underlying`.
- `override`/`final` on every virtual boundary.

Avoid:

- Exceptions and RTTI in library code (the tree uses neither today).
- `std::format`/`std::print` in the library: code size and locale machinery for
  a library that logs through its own logger.
- `std::function`, `std::shared_ptr`, `std::regex`, iostreams and coroutines in
  hot paths or on the hook bridge.
- Any C++ type in `include/dobby.h`.

## Ownership inventory and RAII rules

Raw `new`/`delete` still dominates the old assembler and relocation code
(about 95 `new`/`delete` sites, mostly in `architecture`, `memory` and
`backend`). The plan is to convert them by ownership class:

1. Heap objects with a single owner: `std::unique_ptr` (or a typed alias such
   as `dobby::OwnedLiteArray<T>` for `LiteMutableArray` plus its elements).
2. Executable code chunks and arena pages: `unique_ptr` with a custom deleter
   that returns memory through `CodeAllocator`/`MemoryArena`; never `delete`.
3. Borrowed pointers (callers pass a code buffer in, plugins receive a
   routing object): keep raw pointers and document the non-owning contract.
4. Global registries: own with a smart pointer and release through the
   existing shutdown path, so static destruction order cannot free executable
   memory twice.
5. C API handles: opaque handle values stay C-compatible; the implementation
   owns the object behind the handle.

Destructors stay `noexcept` and never log through a path that can allocate.

## Phased plan

| Phase | Work | Status |
| --- | --- | --- |
| M1 | Vocabulary types in the code-buffer layer: `std::span`, `std::bit_cast`, `std::byte`, defined unaligned access; RAII for relocation label lists | done in this change |
| M2 | RAII for routing buffers and executable code chunks; hook entry/route ownership in the lifecycle | done in this change |
| M3 | `std::span`/`string_view`/`optional` across the runtime layer (ELF image, module import, process maps) | done in this change |
| M4 | Assembler/encoder modernization: `constexpr` encoders, `enum class`, `std::array`, `std::to_underlying` | done in this change |
| M5 | Toolchain hardening: curated warning set for the library, clang-tidy `modernize-*` with `compile_commands.json`, sanitizer CI job, visibility-hidden shared ABI, exception/RTTI audit | done in this change, except the sanitizer CI job |
| M6 | Opportunistic C++26 behind feature-test macros once a second NDK version is validated | groundwork in this change; full adoption still gated on a second NDK |

Each phase is a separate verified commit: both ABIs build (static and shared),
the on-device suite matches the baseline, the host smoke test passes, module
boundaries and exported symbols stay clean, and moved files are formatted with
clang-format.

## M1 details

- `src/support/unaligned.h`: `load_unaligned<T>` / `store_unaligned<T>` built on
  `std::span<std::byte>` and `std::bit_cast`, replacing `reinterpret_cast`
  loads/stores from byte buffers (the old code even carried `#if 0` notes about
  SIGBUS from misalignment).
- `CodeBufferBase`: `EmitBuffer(std::span<const uint8_t>)`, a `Reserve` helper,
  and typed unaligned load/store helpers.
- `CodeBuffer` (ARM/ARM64): all instruction loads, rewrites and emits use the
  helpers instead of type-punning.
- `src/support/object_list.h`: `dobby::OwnedLiteArray<T>`, a `unique_ptr` that
  also destroys the elements of a `LiteMutableArray` through their concrete
  type; used by the Thumb relocation and ARM turbo assemblers instead of
  hand-written destructor loops.

## M2 details

- `InterceptRouting` owns `origin_`, `relocated_`, `trampoline_` (relay chunk)
  and `trampoline_buffer_` with `std::unique_ptr`; `Destroy()` just resets them,
  and the accessors keep returning borrowed raw pointers.
- `SetRelay` and `SetTrampolineBuffer` take ownership explicitly by
  `std::unique_ptr`, so the near-branch and relay generators transfer a chunk
  instead of handing over a raw pointer after patching.
- `DobbyCollectRetiredHooks` destroys a retired entry and its route with
  scoped `unique_ptr` (route first, entry second) instead of manual
  `Destroy`/`delete` pairs.
- The inline-hook and DBI setup paths hold the new `HookEntry` and route in
  `unique_ptr` until registration succeeds, so every failure path cleans up.
- `Interceptor::AddHookEntry` builds the intrusive list node in a
  `unique_ptr` and releases it only after it is linked.
- `DynamicBinaryInstrumentRouting::closure_trampoline_` and the closure
  trampoline entry/code allocations in `ClosureTrampoline::Create...` are
  RAII-owned as well.
- Executable arena pages are still tracked by `MemoryArena`/`NearMemoryArena`
  static page lists and released through `ReleaseAll`; that global ownership
  stays explicit because it must survive until `DobbyReleaseCodeMemory`.

## M3 details

- `ElfImage` carries its program headers as `std::span<const ElfW(Phdr)>`
  instead of a pointer plus count; module import builds the span from the owned
  header vector.
- `ElfFindImportSlots` takes `std::string_view` for the symbol and version
  names, and `ElfReadBuildId` returns `std::optional<std::vector<uint8_t>>`
  instead of a bool plus an output vector.
- `FindFileSymbol` takes `std::span<const uint8_t>` and `std::string_view`
  and returns `std::optional<uintptr_t>`.
- `PackedReader` and `VisitPacked` work on spans, so the APS2 parser no longer
  carries a separate pointer and length.
- Internal module-import helpers use the same vocabulary types; the public
  `Dobby*` C functions are unchanged.

## M4 details

- `LeftShift`/`RightShift` are no longer macros: they are `constexpr`
  function templates in `utility_macro.h` that route enum arguments through
  `std::to_underlying` and otherwise keep the exact mask-and-shift behavior.
- `CPURegister::RegisterType` is an `enum class`, so register classes cannot
  silently mix with integers.
- The duplicated ARM32 `ExecuteState` (assembler, code buffer, trampoline) is
  one `enum class ExecuteState { Arm, Thumb }` in `constants_arm.h`.
- The ARM64 SIMD literal-load encodings use `std::array` instead of a C array.
- The bit-pattern instruction-field enums (`Condition`, `LoadStoreOp`,
  `InstructionFields`, ...) stay plain enums on purpose: they are combined
  with `|` as integer encodings, and an `enum class` there would add casts
  without adding safety.

## M5 details

- `DOBBY_STRICT_WARNINGS` (default ON) adds a curated warning set to the
  per-module OBJECT libraries: `-Wall -Wextra -Wpedantic`, `-Wundef`,
  `-Wformat=2`, `-Wimplicit-fallthrough` and `-Wnull-dereference`. The
  library now builds warning-free with this set for both ABIs.
- Language-extension noise from the logging macros is disabled explicitly
  (`-Wno-gnu-zero-variadic-macro-arguments`, `-Wno-language-extension-token`,
  `-Wno-gnu-statement-expression-from-macro-expansion`), and
  `-Wno-delete-non-abstract-non-virtual-dtor` covers the non-virtual
  destructors in `external/xnucxx`, documented above.
- `CMAKE_EXPORT_COMPILE_COMMANDS` is ON, and `.clang-tidy` selects a curated
  check set (nullptr, override, use-after-move, sizeof/memset/string
  constructors, container-size-empty, redundant smart-pointer get, ...). Run
  it with `clang-tidy -p build/<abi-dir> <file>`; the tree is clean under it.
- `CodeBufferBase` gained a virtual destructor. It is deleted through
  `std::unique_ptr<CodeBufferBase>` in the routing layer while the concrete
  objects are `CodeBuffer` subclasses, so the missing destructor was real UB.
- `NULL` is replaced by `nullptr` throughout `src/` (`include/dobby.h`
  keeps `NULL` because it must stay valid C).
- The remaining warning fixes are mechanical: `#if defined(...)` instead of
  `#if NAME` for feature macros, unnamed unused parameters, removed dead
  locals in the ARM relocation code, explicit sign casts, and aggregate
  initialization via `{}` plus an explicit `struct_size`/`api_version`.
- Visibility is already hidden by default (`-fvisibility=hidden`,
  `-fvisibility-inlines-hidden`) with the exported-symbol gate in
  `scripts/check-public-symbols.py`; exceptions and RTTI stay off
  (`-fno-rtti`, no exception use in the library).
- Still open: a sanitizer CI job (ASan/UBSan needs a device or emulator setup
  that this environment does not provide).

## M6 details

- `src/support/cpp26.h` is the only place that detects C++26. It uses
  `__has_cpp_attribute`, never a compiler version, and every feature keeps a
  C++23 fallback. The header must never be included from `include/dobby.h`.
- `DOBBY_ASSUME(expr)` expands to `[[assume(expr)]]` when the toolchain
  advertises it, to `__builtin_assume` on Clang without the attribute, and to
  an evaluated no-op otherwise. It is used in `load_unaligned`/`store_unaligned`
  for the span-size precondition they already require.
- `expr` must be side-effect free: Clang rejects an assumption that may have
  side effects (`-Wassume`), and even `bytes.size()` is rejected, so bind the
  value to a local first.
- Not adopted: pack indexing and `#embed` (no use case yet), and the C++26
  library types (`std::inplace_vector`, `std::generator`, `std::stacktrace`)
  are still missing from the NDK r30 libc++.
- Full adoption remains gated on validating a second NDK version, as the plan
  requires.