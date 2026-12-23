# 0004: Plugins are optional extensions

- **Status:** Accepted
- **Date:** 2026-12-23

## Context

The tree ships three built-in plugins under `builtin-plugin/`: SymbolResolver, LinkerImageLoadCallback
and BionicLinkerRestriction. `Plugin.SymbolResolver` and `Plugin.LinkerLoadCallback` are ON by
default; `Plugin.Android.BionicLinkerRestriction` is OFF and untested. Plugins currently reach into
`core` and `support`, and the plugin API is part of the public header.

## Decision

- Plugins remain supported as optional extensions that use documented extension points.
- The core library must configure, build and run without any optional plugin.
- `SymbolResolver` and `LinkerLoadCallback` stay default-ON plugins; they remain optional at the
  build level even when enabled by default.
- `BionicLinkerRestriction` stays OFF by default and requires an explicit test before it is
  considered supported.
- Core code must never depend on a plugin for required hooking functionality.

## Alternatives Considered

- **Remove plugins and fold their functionality into core.** Rejected: it bloats the core and
  removes a useful extension point already exposed in the public API.
- **Make every plugin mandatory.** Rejected: it contradicts the goal of a small, testable core and
  makes linker-specific code unavoidable.
- **Drop the plugin system entirely.** Rejected: the linker and symbol behavior is genuinely
  optional and platform-specific.

## Consequences

- CMake keeps `Plugin.*` options and the `DOBBY_HAS_*` macros; plugin dependencies on each other
  (LinkerLoadCallback and BionicLinkerRestriction need SymbolResolver) stay explicit.
- `docs/dependency-map.md` plugin edges (`plugins/*` -> `api`, `core`, `runtime`, `support`)
  define the allowed direction: plugins depend on core, never the reverse.
- The plugin API is covered by `dobby_plugin_api_test`; its known failure must be resolved.

## Trade-offs

- Optional builds multiply the configuration matrix (with and without plugins).
- Keeping plugins as separate modules adds interface surface, but isolates linker-specific code.
