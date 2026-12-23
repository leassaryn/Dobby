# Public API design and compatibility policy

Status: Phase 2 deliverable of [the roadmap](roadmap.md). [api.md](api.md) describes how to *use*
the API; this file defines what may and may not change and how changes are verified.

Scope: Android `arm64-v8a` and `armeabi-v7a` only. The public surface is the C header
`include/dobby.h` plus the exported symbols of `libdobby.so` / `libdobby.a`.

Fixed decisions: API compatibility is a hard requirement (`include/dobby.h` remains the
public header/facade, no exported `Dobby*` symbol may be renamed or removed); the redesign happens
in place; plugins stay supported and optional, never required by core; only Android ARM and ARM64
are supported.

## 1. Compatibility policy

### 1.1 What counts as public

Anything an application can reach by including `dobby.h` and linking the library:

| Category | Examples | Location |
| --- | --- | --- |
| Function names and signatures | `DobbyHook`, `DobbyPrepareEx`, `DobbyHookImportEx` | `dobby.h:197-387`, `407-470` |
| Exported symbol set | every `Dobby*` / `dobby_*` symbol with default visibility | `libdobby.so` |
| Enumerators and numeric values | `DOBBY_ERROR_CONFLICT`, `DOBBY_HOOK_COMMITTED`, `DOBBY_DEFERRED_FAILED` | `dobby.h:139-163`, `312` |
| Struct layout | field order, types, meaning, `struct_size` | `DobbyHookInfo`, `DobbyHookOptions`, `DobbyAddressSpec` |
| Handle representation | `DobbyModuleHandle`, `DobbyImportHandle`, `DobbyDeferredHandle`, `DobbyCallbackHandle` | `dobby.h:284`, `311`, `362`, `461` |
| Macros, constants, return conventions | `DOBBY_API_VERSION`, `DOBBY_IMPORT_PLT`, `DOBBY_HW_BTI`, `RS_SUCCESS` | `dobby.h:133-135`, `197`, `234-239`, `366-367` |
| Callback and context types | `DBICallTy`, `dobby_hook_iterator_t`, `linker_load_callback_t`, `RegisterContext`, `FPReg` | `dobby.h:40-130`, `434`, `446`, `460` |

Frozen: names, signatures, enum values, struct field order/type/meaning, error codes, handles and
return conventions. `RegisterContext` is ABI-visible to DBI handlers, so its field order is frozen.

Legacy declarations in `dobby.h` (`log_set_level`, `CodePatch`, `addr_t`, `MemoryOperationError`,
`dobby_enable_near_branch_trampoline`, `dobby_register_image_load_callback`) are public and
frozen too: deprecated in docs, never removed. The `#if 0` blocks at `dobby.h:5-9` (obfuscated
macro aliases) and `dobby.h:399-403` (`DobbyWrap`) are *not* part of the surface; they stay
disabled because enabling them would rename or re-add exported symbols.

### 1.2 What is explicitly internal

- Everything under `source/`, including `dobby_internal.h`, `DobbyError.h`, `HookLifecycle.h`,
  `PluginSupport/*.h`, `source/include/*`; `builtin-plugin/` and `external/` headers.
- CMake targets other than the exported `Dobby::dobby` target; test executables and fixtures;
  test-only helpers. `tests/plugin_api_test.cc` includes `PluginSupport/PackedRelocations.h` and
  `PluginSupport/ElfSymbols.h`; that is white-box testing, not a public contract. Internal
  headers may change in any release without notice.

### 1.3 Change policy: additive only

1. Never remove, rename, retype or change the meaning of an existing public symbol, struct field,
   enum value or macro. New API is added at the end: functions, structs, enum values, error codes,
   and new bits in existing bitmasks. Never reuse a name or numeric value from a deprecated item.
2. Existing fields keep their meaning even when superseded; the old entry point remains
   implemented. Behavior fixes are allowed, but must not make existing correct callers fail.
3. Versioned structures follow the `struct_size` + `api_version` rules in section 11.

### 1.4 Deprecation

- Deprecation is documentation-only: a `// Deprecated: use X` comment in `dobby.h`, a note in
  `docs/api.md`, and a working implementation. There is no removal milestone.
- Precedent: `DobbyWrap` -> `DobbyInstrument` (`dobby.h:399-437`);
  `dobby_register_image_load_callback` -> `DobbyRegisterImageLoadCallback` (`dobby.h:462-469`).
- New code should not call deprecated APIs; tests still cover them (at least compile and
  error-path coverage).

## 2. Exported-symbol policy

Rules:

- Every exported function is declared in `include/dobby.h` and its definition is annotated
  `PUBLIC` (`source/include/utility_macro.h:59-62`). Release builds use `-fvisibility=hidden
  -fvisibility-inlines-hidden` (`CMakeLists.txt:82`), so only annotated definitions are exported.
- No new mangled C++ exports; public API is `extern "C"`, named `Dobby*` for engine API and
  `dobby_*` for legacy entry points. No exported data objects.
- A symbol exported for a disabled plugin must return a defined error such as
  `DOBBY_ERROR_UNSUPPORTED_FORMAT` (`DobbySetLinkerNamespaceBypass`,
  `source/PluginSupport/DeferredHooks.cpp:283-285`).

Enforcement (required for every release):

1. **Symbol allowlist check.** Keep a checked-in, sorted allowlist of exported C symbols (e.g.
   `tests/api_symbols.txt`). A script runs `nm -D --defined-only` (or `llvm-nm --defined-only
   --dynamic`) on `libdobby.so` for both ABIs in Release and compares the exact set. A missing
   symbol fails (never allowed); a new symbol fails unless allowlist and `dobby.h` were updated
   together. Debug builds are not authoritative (different visibility flags).
2. **`dobby_api_compatibility_test`** (`tests/api_compatibility_test.cc`): behavioral contract
   for lifecycle, error state, conflict/idempotency, resource APIs and thread-local diagnostics.
3. **`dobby_public_api_c_test`** (`tests/public_api_c_test.c`): proves `dobby.h` is valid C23,
   that versioned structs can be initialized from C, and that every family has a callable entry
   point with a defined error path. New public structs/functions are added here.
4. **Link and ABI checks:** a C consumer references every allowlisted symbol and links both the
   static and shared library; `static_assert`s cover `sizeof`/`offsetof` of public structs and
   every enum constant's numeric value (at minimum `DOBBY_ERROR_NONE == 0`).

## 3. Header organization

- `include/dobby.h` stays the single installed public header (`CMakeLists.txt:333`) and the
  facade for all shipped functionality. Its guard is `dobby_h` (`dobby.h:1-2`).
- It includes only `<stdbool.h>`, `<stdint.h>`, `<stddef.h>` (`dobby.h:14-18`); new headers keep
  the same restriction.
- Optional `include/project/*.h` headers are allowed only when a grouping is genuinely useful:
  - Preferred: a thin forwarder with an include guard and `#include <dobby.h>`. "Purely additive":
    `extern "C"`, self-contained, declaring only new symbols (no duplicate or conflicting
    declarations of existing types or functions).
  - `dobby.h` remains sufficient on its own: an application including only `dobby.h` can use
    every shipped feature.
- Forbidden in public headers: C++ includes (`<vector>`, `<string>`, ...), namespaces, classes,
  templates, references, default arguments, overloads, exceptions, `enum class`.
- Every public header compiles standalone as C23 and C++23 with `-Wall -Wextra -Wpedantic`.

## 4. Error model

Declared at `dobby.h:139-160`, implemented in `source/DobbyError.cpp`.

- `DobbyGetLastError()` and `DobbyGetLastSystemError()` read `thread_local` state: each thread has
  its own last error and captured `errno` (`source/DobbyError.cpp:4-6`). Getters do not clear the
  state; capture the error immediately after the operation.
- `DobbyGetErrorMessage(DobbyError)` returns an immutable static string, never `NULL`; unknown
  values return `"unknown Dobby error"`. Compare codes, never strings.
- Successful hook/inspection/resource operations clear a previous error, except
  `DOBBY_ERROR_PROTECTION_RESTORE_FAILED`, a warning that survives success
  (`source/DobbyError.cpp:22-26`): the patch is live, so do not treat the hook as uninstalled.
- Legacy APIs do not promise to update diagnostics: logging, near-branch toggles,
  `DobbySetLinkerNamespaceBypass`, `DobbyBuildVersion`, `DobbySymbolResolver`, and the legacy
  void linker callback registration.
- `int` functions return `RS_SUCCESS`/`RS_FAILED`; pointer functions return `NULL` on failure
  (`dobby.h:133-135`).

Conventions for a new error code:

1. Append it to `DobbyError` (never reorder or insert, `dobby.h:139-157`) and add a one-line
   meaning/action case to `DobbyGetErrorMessage`.
2. Emit it via `DobbyFailure()` (sets the thread-local error, returns `RS_FAILED`) or
   `DobbySetError()`, with the underlying `errno` when one exists.
3. Add it to the error table in `docs/api.md`, cover it with a test, and record real failures as
   `DOBBY_EVENT_ERROR` diagnostics (done by `DobbySetError`).

## 5. Hook lifecycle API states and ownership

```text
Prepare/PrepareEx/Hook/HookEx/Instrument
   (absent) --> PREPARED --Commit--> COMMITTED --Destroy--> (absent, retired)
                    ^                    |
                    +--- failed commit --+   (retry Commit, or Destroy); retired hooks -->
DobbyCollectRetiredHooks / DobbyReleaseCodeMemory
```

- **Prepare** (`DobbyPrepare` `dobby.h:419`, `DobbyPrepareEx` `205`) validates the target,
  relocates the prologue, allocates a trampoline, registers the entry and returns the original
  trampoline through `origin_call`. Target bytes are unchanged.
- **Commit** (`dobby.h:422`) applies the patch. Failure leaves the entry prepared: retry commit
  or call `DobbyDestroy`. **Hook/HookEx** (`410-412`, `206`) combine prepare and commit.
- **Destroy** (`441`) restores bytes and unregisters. Metadata and generated code are retained
  until explicit collection; already-entered callbacks are not freed immediately.
- **Query** (`DobbyQueryHook` `176`) is a snapshot under the operation lock and does not extend
  pointer lifetimes. `DobbyEnumerateHooks` (`447`) iterates a snapshot outside the registry lock.

Idempotency and conflict:

- Repeating the same replacement/handler is a no-op success (`DobbyInstrument` is documented
  idempotent at `dobby.h:435-437`).
- A different replacement for an existing inline entry, or mixing inline hook and instrumentation
  at one address, fails with `DOBBY_ERROR_CONFLICT`. Destroy first. `DobbyDestroy` of an absent
  address fails with `DOBBY_ERROR_NOT_FOUND`; double destroy is not silently accepted.

Original-call ownership:

- The caller owns the returned original pointer and must publish it before redirecting calls. It
  stays valid until `DobbyDestroy`, quiescence and `DobbyCollectRetiredHooks`; it is invalid
  after `DobbyReleaseCodeMemory`. The target module stays loaded for the whole hook lifetime.
  Dobby cannot prove no other thread holds an original pointer; the caller establishes quiescence.

Batch API (`DobbyHookBatch`, `dobby.h:207-224`):

- Accepts 1-4096 requests; rejects duplicates and already-registered targets *before* taking
  ownership (never removes a pre-existing hook). It prepares all, then commits all; on failure it
  destroys owned entries in reverse order.
- `failed_index` is `SIZE_MAX` on success; `prepared`/`committed` count completed work;
  `cause`/`system_error` hold the triggering failure; `rollback_failed` counts failed destroys
  and is reported as `DOBBY_ERROR_ROLLBACK_FAILED`.
- It is management rollback, not atomic publication to executing threads: discard all returned
  original pointers after a failed batch and collect at a safe point.

## 6. Thread-safety guarantees and reentrancy

| API family | Guarantee |
| --- | --- |
| Hook lifecycle/management (`Hook`, `Prepare*`, `Commit`, `Destroy`, `Query`, `Enumerate`, `Batch`, options, `Instrument`) | Serialized by one recursive operation mutex (`source/Interceptor.cpp:13-34`). Safe from multiple threads; each call is atomic as a management operation. Not atomic against threads executing the target: install/remove at load or idle time. |
| Hook iterator callback (`dobby_hook_iterator_t`) | Runs without the registry lock; may call Dobby APIs. Non-zero return stops; entries may change after the snapshot. |
| DBI callback (`DBICallTy`) | Runs without the operation mutex, possibly concurrently. May call `DobbyDestroy`; must not call `DobbyCollectRetiredHooks`/`DobbyReleaseCodeMemory` (returns `DOBBY_ERROR_BUSY`). ARM64: X16/X17 are scratch; do not assume incoming values; do not leave X17 modified if the relocated code must run. |
| Patch coordinator (`dobby.h:273-282`) | `enter`/`leave` run while the operation mutex is held. Callbacks must not reenter management APIs; non-zero `enter` aborts the patch. `leave` pairs with `enter` and reports `applied`. |
| Modules/imports (`dobby.h:284-308`, `362-387`) | Management calls serialized. Address resolution may enter the linker and is rejected from patch-coordinator callbacks. Registries are protected; an individual handle should be used by one thread at a time. |
| Deferred hooks (`dobby.h:311-327`) | Registry mutations serialized. Concurrent mutation during a polling pass returns `DOBBY_ERROR_BUSY`. Installation runs on the polling/loader thread and invokes the patch coordinator. |
| Diagnostics and error getters | Diagnostics use an internal mutex around a fixed queue; callable from any thread, not async-signal-safe, and successful reads preserve the calling thread's last error. Error getters are lock-free thread-local reads. |
| Image-load callbacks | Run from the loader thread on a snapshot, outside the callback-list mutex. A callback may not unregister itself (`DOBBY_ERROR_BUSY`). Keep callback code loaded. |

General callback rules: C++ callbacks must not let exceptions escape into C frames; they must not
block indefinitely or tear down resources they do not own. No user callback runs inside hook or
loader internals, except the patch coordinator by design.

## 7. Plugin API surface and lifecycle

Public plugin APIs (`dobby.h:348-360`, `460-469`):

- `DobbyRegisterImageLoadCallback(callback, &handle)` / `DobbyUnregisterImageLoadCallback(handle)`.
  Duplicate function registration returns the same handle; it is not reference-counted.
  Unregister returns `BUSY` while that callback executes (including self-unregistration); success
  prevents future invocation. Code stays loaded until removal succeeds and frames finish.
- `dobby_register_image_load_callback(callback)` is the legacy void form: no handle, no
  per-callback removal, lazily installs the monitor. Check thread-local diagnostics.
  `DobbyStopImageLoadMonitor()` requires an empty callback list and caller-proven loader-frame
  quiescence; registration restarts monitoring.
- `DobbyQueryPluginState(&state)` reports deferred counts, image callbacks, module/import handles
  and monitor state. It is diagnostic, not an ownership handle.
- `DobbyShutdownPlugins()` requires all deferred requests cancelled, imports destroyed, modules
  released and callbacks unregistered. It removes the internal deferred subscription, stops the
  monitor and disables an owned namespace bypass. It may make partial progress, is idempotent
  after success, and never removes an unrelated user hook.
- `DobbySetLinkerNamespaceBypass(int)` is the optional Android plugin; unavailable private ABI
  returns `DOBBY_ERROR_UNSUPPORTED_FORMAT`, never a guessed-layout write.

Build options: `Plugin.SymbolResolver` (ON), `Plugin.LinkerLoadCallback` (ON),
`Plugin.Android.BionicLinkerRestriction` (OFF, requires SymbolResolver). Core builds with all
three OFF; public plugin symbols stay declared and return `UNSUPPORTED_FORMAT` instead of failing
to link. Handles belong to the caller until unregister/release; plugin state owns no user code.

## 8. Module, symbol and import API contracts

Modules (`dobby.h:284-308`):

- `DobbyAcquireModule(image_name, &handle)` pins an *already loaded* module (no implicit load);
  exact path or unambiguous basename. It also works from constructors.
- `DobbyQueryModule` returns base and path (valid until that handle is released);
  `DobbyGetModuleBuildId(handle, bytes, capacity, &size)` uses the buffer convention: report the
  required size; `bytes = NULL` with `capacity = 0` queries it.
- `DobbyReleaseModule` rejects handles whose module still contains active inline hook targets or
  replacements, import replacements, or registered callback functions. Arbitrary external
  `dlclose` is not intercepted; checks cannot see saved pointers or retired frames.

Address specs (`DobbyAddressSpec`, `dobby.h:297-308`):

- `symbol != NULL`: exact symbol; `symbol == NULL`: load-bias-relative `offset` (ARM32 Thumb bit
  retained). Optional `build_id` (exact GNU build ID) and `expected_bytes` (prologue guard, max
  64 bytes) reject mismatches with `DOBBY_ERROR_CONFLICT`.
- Resolution stays inside the pinned module's executable segments; an exported symbol found in a
  dependency is rejected. Guards do not protect against concurrent external writes.
- `DobbySymbolResolver(image_name, symbol_name)` is the legacy unpinned lookup: module-scoped
  when named, global when NULL, with a bounded private-symbol fallback. It returns a bare pointer
  with no lifetime pin.

Imports (`dobby.h:362-387`):

- `DobbyImportHandle` owns one or more patched slots. `DobbyDestroyImport` restores them;
  `DobbyGetImportOriginal` returns the resolved original. `DobbyHookImport` patches standard
  REL/RELA PLT `JUMP_SLOT` entries; `DobbyHookImportEx` adds standard/Android APS2 `GLOB_DAT` and
  symbol-version selection (`DOBBY_IMPORT_PLT`, `DOBBY_IMPORT_GLOB_DAT`).
- `DobbyInspectImport(slots, capacity, &count)` queries the count when `slots == NULL` or
  capacity is 0. Slot addresses are valid only while the importing module is pinned.
- Existing owned slots and conflicting external changes are rejected. If rollback is incomplete,
  a non-zero output handle remains owned even on failure: retain and retry destroy. Import handles
  are separate from inline-hook enumeration and resource statistics.

## 9. Deferred hook API semantics

`dobby.h:311-327`; detailed contract in [plugins.md](plugins.md).

- `DobbyRegisterDeferredHook(image, spec, replacement, options, &handle)` copies strings and
  guards, pins the module when it appears, and returns an *owned* handle. Success is not a promise
  that the hook installed. States: `PENDING` -> `INSTALLED` | `FAILED`; a failed request may return
  to `PENDING` on retry. `DobbyQueryDeferredHook` reports state, error, target and a *borrowed*
  original.
- `DobbyPollDeferredHooks` retries pending/failed requests at a safe point. It runs
  prepare/commit and the patch coordinator on the calling thread; successful installs are not
  repeated. With the linker plugin enabled, load notifications request another pass; without it,
  polling is the only mechanism.
- An existing hook is a conflict even with an identical replacement: deferred requests never
  adopt another owner's hook.
- `DobbyCancelDeferredHook` removes its own installed hook first and releases the pin. Conflicts
  or a busy module preserve the handle for retry; once cancellation starts, a poll cannot
  reinstall it.
- Trampoline lifetimes follow the normal retire/collect contract; keep the module loaded until quiescent.

## 10. Diagnostics and resource-management API

- `DobbyEnableDiagnostics(enabled)` clears the queue and drop counter; the queue is bounded
  (256 events). `DobbyReadDiagnostics(events, capacity, count, dropped)` drains it; NULL storage
  with capacity 0 queries the pending count. Sequence numbers are monotonic, and the dropped
  count reports overwritten oldest events. Events are snapshots, not ownership handles; not for
  async signal handlers.
- `DobbyGetResourceStats(&stats)` reports registered/retired hooks and retained executable/data
  arena capacity (including unused space; not a process heap measurement).
  `DobbyCollectRetiredHooks(&released_count)` frees retired metadata only after all hook/DBI
  frames finished and saved trampoline pointers are unused. Never call from a DBI callback.
- `DobbyReleaseCodeMemory(&released_bytes)` is explicit quiescent teardown: no registered hooks,
  no in-flight frames, no retained pointers. It invalidates *all* previous trampoline pointers;
  the library stays usable with fresh pools afterwards. Count outputs are optional (`NULL`).
- `DobbyAnalyzeTarget` is a read-only estimate: no executable allocation or registry mutation,
  with unknown instruction effects reported explicitly (`dobby.h:242-270`).

## 11. ABI and versioning rules

- **Library version**: `DobbyBuildVersion()` (`dobby.h:407`) returns
  `Dobby <major>.<minor>.<patch>[+hash]`, from `project(Dobby VERSION 1.1.1)` (`CMakeLists.txt:4`,
  `280-292`).
- **API version**: `DOBBY_API_VERSION` is `1u` (`dobby.h:197`). Versioned structs carry
  `struct_size` and `api_version`; the library requires `struct_size >= sizeof(current)` and
  `api_version == DOBBY_API_VERSION` (`DobbyHookBatch`, `DobbyGetRuntimeInfo`,
  `source/ModernAPI.cpp`). Undersized structs and unknown versions are rejected with
  `DOBBY_ERROR_INVALID_ARGUMENT`.
- **Struct rules**: initialize with `struct_size = sizeof(value)` and
  `api_version = DOBBY_API_VERSION`. The library writes only fields it knows; reserved tail space
  in a larger caller struct is not written. Never shrink, reorder or retype a field. Fixed structs
  without `api_version` (`DobbyHookInfo`, `DobbyHookRequest`, `DobbyImportSlotInfo`,
  `DobbyDiagnosticEvent`, `HookEntryInfo`) are frozen.
- Append fields at the end with natural alignment; `struct_size` includes padding; add
  `static_assert` for size and offsets. **Enums** append only; new groups use explicit values.
  **Feature bits** (`DOBBY_HW_*`, `DOBBY_FEATURE_*`, `DOBBY_IMPORT_*`) are bitmasks: add bits,
  never redefine one. **Handles** stay `uint64_t`; zero is invalid and stays opaque.

A **minor** release may add exported functions, structs, enum values, error codes, feature bits
and optional plugin APIs, plus documentation and behavior fixes. Growing an existing versioned
struct is source-compatible after recompiling but breaks prebuilt callers (the `struct_size >=
sizeof(current)` check): prefer a new struct or function; if a struct must grow, document it in the
release notes and update `docs/api.md`.

A **major** release may contain nothing on the current surface: the ABI is never broken, and a
future incompatible API would need a new header/namespace as a separate project decision.

## 12. Testing requirements for API changes

For **both** `arm64-v8a` and `armeabi-v7a`, static and shared:

1. Clean Debug and Release build with `-Wall -Wextra -Wpedantic`; no new warnings.
2. Exported-symbol allowlist check on the Release shared library (no unexpected addition or
   removal).
3. `dobby_public_api_c_test`: C23 compile and basic use of every new struct/function.
4. `dobby_api_compatibility_test`: lifecycle, conflict, idempotency, invalid arguments,
   version/size rejection, thread-local error isolation, resource APIs.
5. `dobby_modern_api_test` for versioned options, batch, patch coordinator and diagnostics;
   `dobby_plugin_api_test` for modules/imports/deferred/callbacks; `dobby_linker_callback_test`
   for loader callbacks; `dobby_hook_safety_test` for invalid/boundary targets.
6. A C++23 consumer compiles against the installed header, links the installed CMake target, and
   the tests run on a device through `scripts/run-android-tests.py` with JSON evidence; "it builds"
   is not proof.
7. Documentation updated in the same change: `docs/api.md`, plus this file if a policy changes.

Checklist for a new public API: real use case; declared in `dobby.h`; C-compatible; `Dobby*`
name with no reuse; versioned structs start with `struct_size`/`api_version`; returns
`RS_SUCCESS`/`RS_FAILED` with a thread-local error; documents thread-safety, ownership, lifetime
and quiescence; allowlist, tests and `docs/api.md` updated.