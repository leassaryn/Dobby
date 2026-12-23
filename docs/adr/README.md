# Architecture Decision Records

Index of decisions for the Dobby Android ARM/ARM64 redesign. Each ADR is immutable once
accepted; supersede it with a new record instead of rewriting history.

| ADR | Title | Status | Summary |
| --- | ----- | ------ | ------- |
| [0001](0001-keep-dobby-api-compatibility.md) | Keep Dobby API compatibility | Accepted | `include/dobby.h` stays the public facade; additive evolution only. |
| [0002](0002-in-place-redesign.md) | Redesign in place | Accepted | Gradual, verified steps in this repository, not a successor tree. |
| [0003](0003-arm-and-arm64-only.md) | ARM and ARM64 only | Accepted | x86/x64 and other platforms are out of scope; Android ARM/ARM64 only. |
| [0004](0004-optional-plugins.md) | Plugins are optional | Accepted | Core builds and runs without plugins; SymbolResolver and LinkerLoadCallback stay default-ON. |
| [0005](0005-module-boundaries-and-allowed-edges.md) | Module boundaries and allowed edges | Proposed | Target modules with an acyclic allowed-edge matrix; current tree is one SCC. |
| [0006](0006-move-only-before-behavior.md) | Move only before behavior | Proposed | Structural moves are separate verified commits from behavior changes. |
| [0007](0007-preserve-android-hard-invariants.md) | Preserve Android hard invariants | Accepted | 16 KB pages, BTI, PAC, ADRP 4 KB granularity, module pinning. |
