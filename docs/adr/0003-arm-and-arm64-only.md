# 0003: ARM and ARM64 only

- **Status:** Accepted
- **Date:** 2026-12-23

## Context

The project targets Android userspace on `arm64-v8a` and `armeabi-v7a`. Commit `14cb6be`
("feat: rebuild Dobby for modern Android ARM/ARM64") removed the cross-platform layers, and the
root CMake configuration now fails for any other processor. Linux/Termux is used only for local
smoke tests; Android is the release target.

## Decision

- Supported architectures are ARM (`armeabi-v7a`) and ARM64 (`arm64-v8a`) only.
- x86, x64 and every other platform are out of scope and stay removed.
- Architecture-specific code lives in separate `arm` and `arm64` backends; neutral code contains
  no scattered instruction-set conditionals.
- Build configuration continues to reject unsupported processors explicitly.

## Alternatives Considered

- **Retain the generic portability layer** (`UnifiedInterface`, x86/x64 relocation paths).
  Rejected: it is unused on the target platform and is a source of coupling and dead code.
- **Support Linux desktop as a second target.** Rejected: the host build exists only to run smoke
  tests, not to ship a supported platform.
- **Keep x86/x64 behind a build option.** Rejected: an unmaintained, untested option is worse than
  a clear scope boundary.

## Consequences

- The `UserMode/UnifiedInterface` layer is an `INVESTIGATE` candidate for removal or merging
  (`docs/legacy-disposition.md`).
- Platform-neutral abstractions must justify themselves against the Android-only reality.
- The public header may keep legacy preprocessor blocks for source compatibility, but only ARM and
  ARM64 paths are compiled and tested.

## Trade-offs

- Narrow scope makes the code simpler and testable, but the fork cannot be reused on x86 hosts or
  non-Android systems without renewed work.
- Host smoke tests still rely on a Linux-like environment; that is a convenience, not a target.
