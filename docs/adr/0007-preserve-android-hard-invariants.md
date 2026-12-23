# 0007: Preserve Android hard invariants

- **Status:** Accepted
- **Date:** 2026-12-23

## Context

The library patches live process code on Android ARM and ARM64. Several properties are not
optional features but correctness and security requirements of the platform and of the hook
lifecycle. They are easy to break during a structural redesign because no local test may cover them
(the baseline device reports no BTI, PAC or 16 KB pages).

## Decision

The following invariants are preserved by every change:

1. **16 KB page compatibility.** 64-bit Android targets stay compatible with 16 KB pages. The
   `dobby` target propagates `-Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384`; ELF
   alignment is verified with `python3 scripts/check-elf-alignment.py <elf files>`.
2. **BTI landing pads.** Every indirect branch target the library creates or redirects to has a
   valid BTI landing pad when BTI is enabled.
3. **PAC balance.** Pointer signing and authentication stay balanced across trampolines, stubs and
   saved contexts.
4. **ARM64 ADRP granularity stays 4 KB.** The instruction's PC-relative granularity is 4 KB even
   when the kernel page size is 16 KB; it must not be "fixed" to the page size.
5. **Module pinning.** The target module stays loaded for the whole hook lifetime; the caller keeps
   the target code mapped and quiescent.

## Alternatives Considered

- **Treat these as best-effort optimizations.** Rejected: each failure is a crash, corruption or
  security regression on real devices.
- **Rely on runtime detection alone.** Rejected: the library must be correct on devices that
  enable BTI/PAC/16 KB pages even if the local device does not.
- **Change ADRP granularity with the page size.** Rejected: it would mis-encode relocations.

## Consequences

- Relocation and trampoline code keeps explicit 4 KB arithmetic independent of `page_size`.
- Feature-gated tests (`--require-16k --require-bti --require-pac`) report skips rather than false
  passes when a device lacks the capability.
- Reviewers reject changes that silently drop a landing pad, unbalance a PAC operation, or change
  the page-size linker flags.

## Trade-offs

- These constraints limit how much trampoline and memory code can be simplified.
- Some invariants cannot be verified on every local device, so they depend on careful review and
  on CI devices that expose the features.
