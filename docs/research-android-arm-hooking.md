# Modern Android ARM/ARM64 Native Hooking

**Research for Dobby, Android 10 (API 29) through Android 17 (API 37)**

Status: research note, not a compatibility certification. This document records what was verified against primary sources on 2026-12-23, what was inferred, and what could not be checked from this machine.

## 0. Scope, method, and how to read the claims

**In scope**

- `armeabi-v7a`: 32-bit ARM CPUs, Thumb-2 and NEON (`https://developer.android.com/ndk/guides/abis`, section *Supported ABIs*).
- `arm64-v8a`: 64-bit ARM CPUs (same page).
- Android 10 (API 29) through Android 17 (API 37), inclusive.

**Out of scope**

- x86 and x86_64 (`x86`, `x86_64`) and any MIPS remnants. The project is being narrowed to ARM and ARM64.

**Verification markers used below**

| Marker | Meaning |
| --- | --- |
| **V-R** | Verified directly in this repository, cited as `path:line`. |
| **V-A** | Verified in AOSP source fetched from `android.googlesource.com` (file and line cited). |
| **V-D** | Verified in Android developer documentation fetched from `developer.android.com` (URL and quoted section). |
| **V-L** | Verified in LLVM or Linux kernel documentation/tests fetched from their primary locations. |
| **I** | Inference drawn from one or more verified facts. The reasoning is stated. |
| **U** | Uncertain. Not verifiable from this machine, or not checked in this session. |

**Method and limitations**

- Web search was unavailable in this session (the search integration returned HTTP 402/429), so sources were fetched directly from known official URLs.
- The Arm Architecture Reference Manual (DDI 0487) could not be retrieved as text: `https://developer.arm.com/documentation/ddi0487/latest/` is a JavaScript-driven page. Architectural claims are therefore cross-checked against LLVM MC tests, Arm ABI documents, AOSP/bionic code, and Linux kernel documentation. Exact Arm ARM section numbers are marked **U**.
- No device or emulator tests were run for this document. Repository runtime evidence is quoted from `docs/compatibility.md`, dated 2026-10-24 (NDK 29.0.14206865, Android 14 / API 34, 4096-byte pages).
- Instruction encoding ranges (branch reach, immediate widths) are derived from the encodings and marked **I** where no fetched primary source states the number.

---

## 1. Platform constraints, API 29 to API 37

### 1.1 ABI baseline and 32-bit status

- `armeabi-v7a` is the 32-bit ARM ABI and "includes Thumb-2 and Neon" (`https://developer.android.com/ndk/guides/abis`). **V-D**
- `arm64-v8a` is the 64-bit ARM ABI (same page). **V-D**
- Google Play requires a 64-bit version for apps with native code, and "for each native 32-bit architecture you support you must include the corresponding 64-bit architecture" (`https://developer.android.com/google/play/requirements/64-bit`, lines 395-398 of the rendered text). The same page speaks of running in "a 64-bit-only environment" (line 413). **V-D**
- The NDK still builds `armeabi-v7a` by default: the ABIs page says Gradle/ndk-build build "all non-deprecated ABIs by default", and `APP_ABI := all` is described as including deprecated ones. The exact deprecation status of `armeabi-v7a` for a given NDK release is **U**; do not assume 32-bit support is permanent, and do not remove it yet.

**Implication for Dobby:** both ARM32 and ARM64 relocation paths remain required for API 29-37. The 64-bit-only trend (above) means ARM64 is the long-term priority, but 32-bit devices still exist in the supported range.

### 1.2 Page size: 4 KB to 16 KB

Verified from `https://developer.android.com/guide/practices/page-sizes`:

- Android historically supported only 4 KB pages; "Beginning with Android 15, AOSP supports devices that are configured to use a page size of 16 KB" (lines 371-374). **V-D**
- "Without recompiling, apps won't work on 16 KB devices in future Android releases" (line 383). **V-D**
- Google Play: apps targeting Android 15 (API 35) and higher must support 16 KB page sizes on 64-bit devices; "Starting February 1, 2027, if your app updates don't support 16 KB memory page sizes, you won't be able to release these updates" (lines 392-394). **V-D**
- ELF `LOAD` segments must be 16 KB aligned, and the end of `GNU_RELRO` (`VirtAddr + MemSiz`) must be 16 KB aligned, otherwise the linker's read-only rounding can make adjacent writable data read-only and crash with `SIGSEGV` (lines 520-523, 539-544). **V-D**
- Code must not hard-code `PAGE_SIZE`/4096: use `getpagesize()` or `sysconf(_SC_PAGESIZE)`; `PAGE_SIZE` is undefined on 64-bit ABIs by default in NDK r28+ (lines 717-734). **V-D**

**Repository state**

- Dobby reads the page size at runtime: `source/MemoryAllocator/NearMemoryArena.cc:32` (`const addr_t page_size = OSMemory::PageSize();`) and aligns the search range with it (lines 35-36). **V-R**
- The project already propagates 16 KB ELF alignment to consumers (`-Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384`, per `AGENTS.md`). **V-R**
- `docs/compatibility.md` states plainly: "Actual 16 KB page runtime | Not run: available device uses 4 KB". **V-R**

**Architectural page size is not OS page size**

- `ADRP` forms an address from `PC & ~0xfff` plus a 4 KB-scaled immediate: `source/InstructionRelocation/InstructionPlan.h:55` (`(pc & ~uintptr_t{4095}) + imm * 4096`) and `source/core/modules/assembler/assembler-arm64.h:705-707` (`ALIGN(from, 0x1000)`). **V-R**
- Therefore ADRP relocation must stay 4 KB-granular on a 16 KB device. Never derive ADRP page bits from `getpagesize()`. This is consistent with the warning in `AGENTS.md` ("ARM64 ADRP granularity stays 4 KB and must not be changed to 16 KB"). **V-R + I**

### 1.3 W^X, SELinux, and executable memory

AOSP `system/sepolicy` (fetched from `android.googlesource.com`):

- `private/app.te:189`: `allow appdomain self:process execmem;` -- app processes may create anonymous executable memory. **V-A**
- `private/domain.te:1324-1337`: `neverallow` on `execmod` for `file_type` except `apk_data_file`, `app_data_file`, `asec_public_file`; the comment says "Text relocations and modification of executable pages are unsafe." **V-A**
- `private/domain.te:1339-1342`: "Do not allow making the stack or heap executable"; `neverallow * self:process { execstack execheap };`. **V-A**

**Interpretation (I):**

- JIT-style anonymous executable memory is the policy-sanctioned path for apps (`execmem`).
- Making a *file-backed* system library's text writable and then executable is restricted: `execmod` is neverallowed for ordinary `file_type`s. An APK's own code (`apk_data_file`) is the documented exception.
- Consequence: a hook engine that patches system library code in an app process cannot assume `mprotect(PROT_WRITE|PROT_EXEC)` will succeed on every API/device. It must probe, handle `EACCES`, and prefer strategies that do not require `execmod` on system files. This must be measured, not assumed.

Other linker constraints:

- Private platform APIs are enforced for target API >= 24 (`https://android.googlesource.com/platform/bionic/+/refs/heads/main/android-changes-for-ndk-developers.md`, section *Private API*). **V-A**
- Text relocations are enforced for target API >= 23; this was only a change for 32-bit, because "64-bit never supported text relocations" (same document, section *Text Relocations*). **V-A**
- The linker explicitly permits `memfd_create()` for apps by skipping the `realpath` accessibility check for tmpfs-backed files (`linker/linker.cpp:1215-1217`). **V-A**

### 1.4 Control-flow integrity: BTI, PAC, MTE, SCS

**BTI (Branch Target Identification)**

- Encodings from LLVM's `llvm/test/MC/AArch64/armv8.5a-bti.s`: `bti` = `0xd503241f`, `bti c` = `0xd503245f`, `bti j` = `0xd503249f`, `bti jc` = `0xd50324df`. **V-L**
- bionic maps executable segments with `PROT_BTI` when the ELF's GNU property note says the object is BTI-compatible (`linker/linker_phdr.cpp:207-208`). **V-A**
- Dobby recognizes explicit BTI landing pads (`0xd503245f`, `0xd503249f`, `0xd50324df`) at the target entry: `source/TargetAnalysis.cpp:44`; `source/InterceptRouting/InterceptRouting.cpp:14-16`. **V-R**
- If the target begins with `PACIASP` (`0xd503233f`) or `PACIBSP` (`0xd503237f`), Dobby marks `needs_bti_prefix` and substitutes `BTI C` while relocating the signing (`source/TargetAnalysis.cpp:46`; `source/InterceptRouting/InterceptRouting.cpp:18-19, 116-121`). **V-R**

**PAC (Pointer Authentication)**

- Linux kernel documentation: ARMv8.3-PAuth adds instructions to insert and verify a Pointer Authentication Code (PAC) derived from a pointer, a modifier such as the stack pointer, and a secret key (`https://docs.kernel.org/arch/arm64/pointer-authentication.html`, lines 86-104). **V-L**
- The PAC occupies bits of the pointer; in the absence of the extension the instructions are NOPs (same document, lines 99-104). **V-L**

**MTE (Memory Tagging Extension)**

- Linux kernel documentation: MTE is an ARMv8.5 feature built on TBI; there is an allocation tag per 16-byte granule, and the logical tag is derived from bits 59-56 of the virtual address (`https://docs.kernel.org/arch/arm64/memory-tagging-extension.html`, lines 86-97). **V-L**
- bionic applies MTE tags to global variables during relocation (`linker/linker_relocate.cpp:322, 333, 350`). **V-A**

**Dobby's own contract**

- `include/dobby.h:228-234` exposes `DOBBY_HW_BTI`, `DOBBY_HW_PAC`, `DOBBY_HW_MTE`, with the comment "detected, NOT a runtime compatibility certification". **V-R**
- `source/ModernAPI.cpp:80-81` sets the BTI bit from `AT_HWCAP2 & HWCAP2_BTI`. **V-R**
- When patching, Dobby reads `/proc/self/smaps` and preserves `PROT_BTI`/`PROT_MTE` (`source/UserMode/ExecMemory/code-patch-tool-posix.cc:21, 32-38, 66-68`). **V-R**

**SCS (Shadow Call Stack)**: not investigated in this session. **U**

### 1.5 Linker namespaces, APEX, and packed relocations

- Namespace accessibility is enforced by the linker; inaccessible libraries produce an error unless exempt (`linker/linker.cpp:1215-1232`). **V-A**
- The platform uses RELR relocations ("The platform typically uses RELR instead of [R_GENERIC_RELATIVE]", `linker/linker_relocate.cpp:316-319`), stored as `ElfW(Relr)* relr_` and `size_t relr_count_` in `linker/linker_soinfo.h:485-486`. **V-A**
- Android packed relocations use the `APS2` format. Dobby implements a bounded SLEB128 decoder (`source/PluginSupport/PackedRelocations.h:8, 46`). **V-R**
- Dobby reads `DT_ANDROID_REL`/`DT_ANDROID_RELA` (`source/ModuleImport.cpp:144-165`) and dispatches standard `JUMP_SLOT`/`GLOB_DAT` plus packed tables (`source/ModuleImport.cpp:271-298, 361-363`). **V-R**
- `DT_RELR` and `DT_ANDROID_RELR` are parsed and validated in `source/ModuleImport.cpp` (`ValidateRelr`): entry size, address entries, bitmap expansion and in-module bounds. RELR encodes only relative relocations, so it can never name an import slot; the fixture `libdobby_test_relr.so` proves import hooking still works in a RELR-linked module. **V-R**
- APEX specifics (paths such as `/apex/...`, per-APEX linker namespaces) were not fetched in this session. Treat as **U**; the namespace mechanism above is the part that is verified.

### 1.6 API-level timeline (only verified entries)

| API | Android | Verified hooking-relevant signal | Status |
| --- | --- | --- | --- |
| 29 | 10 | Baseline of the range. Private-API (>=24) and text-relocation (>=23) enforcement already apply. | **V-A** for the rules; no API-29-specific doc fetched. |
| 30 | 11 | Nothing hooking-specific verified in this session. | **U** |
| 31 | 12 | Nothing hooking-specific verified in this session. 64-bit-only devices are mentioned generally in the Play 64-bit doc. | **U** |
| 32 | 12L | Nothing hooking-specific verified. | **U** |
| 33 | 13 | Nothing hooking-specific verified. Use as a device sample. | **U** |
| 34 | 14 | Repository evidence was produced on Android 14 / API 34, 4 KB pages (`docs/compatibility.md`). | **V-R** |
| 35 | 15 | AOSP supports 16 KB page-size devices starting with Android 15 (`page-sizes`, 371-374). | **V-D** |
| 36 | 16 | Android 16 behavior-changes page fetched; no hooking-specific native change was verified. | **U** for anything not listed there. |
| 37 | 17 | Android 17 docs exist, with API 36 -> API 37 and Beta 2 -> API 37 diffs (`https://developer.android.com/about/versions/17`). No hooking-specific change verified. | **V-D (existence)**; content **U**. |

**Rule for the document and for CI:** absence of a verified change is not evidence that nothing changed. The API 29/33/35/36/37 matrix exists to discover changes empirically.

---

## 2. ARM64 (AArch64) instruction relocation

### 2.1 Classification of instructions at a patch site

The relocator must classify each instruction before copying it. The following table is the required policy model; the "Dobby today" column cites the current code.

| Class | A64 examples | Why it needs care | Required policy | Dobby today |
| --- | --- | --- | --- | --- |
| PC-relative address | `ADR`, `ADRP` | Target depends on the original PC; ADRP is 4 KB-granular. | Recompute against the relocated PC. | Handled; `InstructionPlan.h:52-55`, `assembler-arm64.h:705-707`. |
| PC-relative literal | `LDR` (literal), `LDRSW`, `PRFM` | Literal may lie inside the overwritten span. | Copy the literal into the trampoline pool and rewrite the load. | Handled; `ARM64InstructionRelocation.cc:176-211, 365-390`. |
| Direct branch | `B`, `BL`, `B.cond`, `CBZ/CBNZ`, `TBZ/TBNZ` | Must retarget; `BL` must preserve `LR`. | Emit far branch through a scratch register; distinguish call from jump. | Handled; `ARM64InstructionRelocation.cc:242-321` (`blr` vs `br`). |
| Register branch | `BR`, `BLR`, `RET` | No PC-relative operand. | Treat as terminal for the relocation window. | Implicitly copied; explicit policy **U**. |
| Hints / landing pads | `BTI*`, `PACIASP`, `PACIBSP`, `HINT`, `NOP` | BTI is an enforcement boundary; PAC signs with SP. | Preserve BTI; re-sign PAC around the relocated body. | Partially; `TargetAnalysis.cpp:44-46`, `InterceptRouting.cpp:14-19, 116-121`. |
| Ordinary data processing / memory | `ADD`, `LDR`, `STP`, `LDP`, atomics (`LDADD`, `CAS`, `SWP`) | Copyable, but exclusive sequences (`LDXR`/`STXR`) must not be split. | Copy; mark exclusive pairs atomic. | Copy; explicit exclusives policy **U**. |
| MTE | `IRG`, `ADDG`, `SUBG`, `GMI`, `LDG`, `STG`, `STZG` | Tagged pointers; scratch registers may carry tags; `LDG` can fault. | Copy and preserve tag semantics; never strip tags from addresses. | **U**; no explicit MTE relocation policy found. |
| MOPS | `CPYF*`, `CPYFM*`, `CPYM*`, `SETF*`, `SETM*` | Multi-instruction memory operations can fault mid-sequence; splitting them changes restart semantics. | Treat the sequence as indivisible; never place a hook in the middle. | **U**; no MOPS handling found. |
| SVE/SME | SVE/SME vector and predicate instructions | Variable-length state; some have PC-relative or faulting behavior; save/restore is expensive. | Deny by default unless explicitly modeled. | **U**. |
| Exception / system | `SVC`, `BRK`, `HLT`, `MRS/MSR` | Control transfer or privileged state. | Deny or handle as terminal. | **U**. |

### 2.2 Range arithmetic

- `B`/`BL` carry a 26-bit signed word offset (`imm26 << 2`), i.e. +/-128 MB. The Arm ABI document distinguishes `R_AARCH64_CALL26` for `BL` and `R_AARCH64_JUMP26` for `B` (`https://github.com/ARM-software/abi-aa/blob/main/aaelf64/aaelf64.rst`, around line 1318). **V-A for the relocation names; I for the byte range.**
- `B.cond` and `CBZ/CBNZ` have a 19-bit signed word offset (+/-1 MB); `TBZ/TBNZ` have a 14-bit signed word offset (+/-32 KB). **I** (encoding field widths).
- `ADR` reaches +/-1 MB; `ADRP` reaches +/-4 GB at 4 KB granularity. **I** (encoding field widths).
- A near trampoline must be within reach of the original branch. Dobby searches for a free page near the target and validates that the returned mapping is inside the requested window (`source/MemoryAllocator/NearMemoryArena.cc:31-54`). **V-R**

### 2.3 BTI and PAC at the patch site

Verified behavior in the repository:

- The first instruction is inspected for explicit BTI (`0xd503245f`, `0xd503249f`, `0xd50324df`) and for PAC prologues (`0xd503233f`, `0xd503237f`) (`source/TargetAnalysis.cpp:44-46`). **V-R**
- An explicit BTI is kept at the public entry. A PAC prologue is replaced by `BTI C`, and its signing is relocated (`source/InterceptRouting/InterceptRouting.cpp:14-19`). **V-R**
- The trampoline gets a BTI prefix when `needs_bti_prefix` is set (`source/InterceptRouting/InterceptRouting.cpp:116-121`). **V-R**

**Inference (I):** relocating `PACIASP` is not a pure copy. `PACIASP` signs `LR` with `SP` as modifier; if the relocated instruction executes with a different `SP`, the corresponding `AUTIASP` in the function epilogue will fail. A correct implementation must either keep the same `SP` relationship across the relocated region, or re-sign/authenticate explicitly. Dobby's current substitution-plus-relocation approach needs a dedicated PAC test on real hardware before it can be called correct.

### 2.4 Current ARM64 implementation: strengths and gaps

Strengths:

- Literal loads are recognized and their pools copied, including overlap detection with the overwritten span (`source/InstructionRelocation/arm64/ARM64InstructionRelocation.cc:176-211, 365-390`). **V-R**
- Branch fixups distinguish `bl`/`blr` from `b`/`br` (lines 242-246, 269-270, 295-296, 320-321). **V-R**
- The code is staged and patched before publication (comment at lines 377-390). **V-R**

Gaps (each verified by absence or by the comments in the code):

- Scratch register use is fixed to `TMP_REG_0` (`source/core/modules/assembler/assembler-arm64.h:36`), with source comments literally asking "should we replace with `Ldr` to set X17?" (`ARM64InstructionRelocation.cc:193, 242`). A fixed scratch register is unsafe if the instruction being relocated reads it. **V-R**
- No MOPS, SVE/SME, MTE, or exclusive-monitor policy was found. **V-R (absence)**
- PAC handling is limited to the first instruction (prologue) and does not model the epilogue. **V-R + I**

---

## 3. ARM32 (A32/T32) instruction relocation

### 3.1 Architectural facts that drive the design

- Thumb state addresses have bit 0 set; the relocation code tracks this and switches between ARM and Thumb (`source/InstructionRelocation/arm/ARMInstructionRelocation.cc:878-908`). **V-R**
- Thumb PC reads are offset by 4: `#define Thumb_PC_OFFSET 4` (`source/core/modules/assembler/assembler-arm.h:22`), used at `ARMInstructionRelocation.cc:623-624, 724`. **V-R**
- ARM-state PC reads are offset by 8 (architectural, **I**; the ARM relocator handles ARM instructions separately, `ARMInstructionRelocation.cc:47-68`).
- **IT blocks are indivisible.** In Thumb-2, `IT` establishes ITSTATE for the next 1-4 instructions. Branching into the middle of a block, or splitting it across a trampoline boundary, changes condition evaluation. Dobby models this explicitly: `ThumbItCopyable` (`source/InstructionRelocation/InstructionPlan.h:98-104`) and `ThumbItSize` (`:106-126`), used by `ARMInstructionRelocation.cc:652`. **V-R**
- Thumb `BL`/`BLX` come in T1/T2 forms; the relocator has separate cases (`ARMInstructionRelocation.cc:229-233, 414-435`). **V-R**
- Literal loads exist in both Thumb1 (`:250-273`) and Thumb2 (`:500-529`), and the relocator checks whether a literal lies inside the original span (`:572-574, 672-674`). **V-R**

### 3.2 Required policy

| Class | T32/A32 examples | Policy |
| --- | --- | --- |
| IT block | `IT`, `ITT`, `ITE`, ... | Copy the whole block or reject the patch site. Never emit a branch inside it. |
| PC-relative literal | `LDR Rd, [PC, #imm]`, `VLDR`, `ADR` | Snapshot the literal; ARM `ADR` uses a rotated immediate, not a plain load. |
| Direct branch | `B`, `BL`, `BLX`, `B<cond>` | Retarget; preserve `LR` for calls; preserve mode switch for `BLX`. |
| Mode switch | `BX`, `BLX` | Track target state (ARM vs Thumb) in the trampoline. |
| Wide Thumb | 32-bit encodings | Decode length first (`ThumbWide`, `InstructionPlan.h:128-135`). |
| Exclusive pair | `LDREX`/`STREX` | Do not split. |
| Unsupported | VFP/NEON edge cases, coprocessor | Reject explicitly. |

### 3.3 Current implementation assessment

- The ARM/Thumb relocator is a large legacy file (957 lines per the earlier survey) with hand-written Thumb1 and Thumb2 paths (`Thumb1RelocateSingleInstr` at `:177`, `Thumb2RelocateSingleInstr` at `:354`). **V-R**
- IT support is explicitly a "documented subset" (`docs/compatibility.md`, *Known limits*). **V-R**
- The ARM path has no near-branch trampoline equivalent in this survey; the near-branch plugin is exercised on ARM64. **U** for exact ARM behavior; verify in `source/InterceptRouting/RoutingPlugin/NearBranchTrampoline/`.

---

## 4. Assembler and code generation

### 4.1 Existing building blocks

| Component | Evidence | Contract |
| --- | --- | --- |
| ARM64 assembler | `source/core/modules/assembler/assembler-arm64.h` | `TMP_REG_0 = X(ARM64_TMP_REG_NDX_0)` (`:36`); ADRP page math (`:705-707`); `Mov`, `Ldr`, `Emit`. |
| ARM assembler | `source/core/modules/assembler/assembler-arm.h` | `Thumb_PC_OFFSET 4` (`:22`); `TMP_REG_0 = r12` (`:32`). |
| Codegen (ARM64 far branch) | `source/core/modules/codegen/codegen-arm64.cc:15-16` | `Ldr(TMP_REG_0, &address_ptr); br(TMP_REG_0);` |
| Turbo assembler | used throughout `ARM64InstructionRelocation.cc` | `LiteralLdrBranch`, `Emit`, label pool (`:362-390`). |

### 4.2 Requirements for the ARM-only rewrite

1. **Two emitters, one interface.** A64 and T32/A32 emitters behind a common `CodeEmitter` that can emit a branch to an absolute address, a literal load, and a prologue/epilogue.
2. **Scratch allocator, not a fixed register.** `TMP_REG_0` is a single global choice today. The allocator must know which registers the relocated instruction reads/writes, prefer registers not live at the patch point, and record what it clobbered. `x16`/`x17` are the conventional intra-procedure-call scratch registers in the AArch64 ABI, but this must be modeled per instruction, not assumed. **I**
3. **BTI/PAC-aware prologue.** If the target had a BTI landing pad or a PAC prologue, the trampoline entry must be a valid landing pad and the PAC must balance (`source/InterceptRouting/InterceptRouting.cpp:14-19, 116-121`). **V-R**
4. **Literal pools.** Pools must be page-size-agnostic, placed after the relocated body, and reachable from every rewritten load. The existing pool code (`ARM64InstructionRelocation.cc:365-390`) is the starting point. **V-R**
5. **Deterministic encodings.** Every emitted instruction must be validated against `llvm-mc`; the repo already has this harness (`tests/relocation/check_llvm_encoding.py`, wired at `CMakeLists.txt:498-501`). **V-R**
6. **No fixed page size.** All buffer growth and alignment must use runtime page size, never `0x1000`. **V-D** (see 1.2).

---

## 5. Trampolines and bridges

### 5.1 Components in the repository

| Component | Evidence | Role |
| --- | --- | --- |
| Near-branch routing | `source/InterceptRouting/RoutingPlugin/NearBranchTrampoline/NeaBranchTrampoline.cc:34-37` | Allocates a near trampoline buffer via `GenerateNearTrampolineBuffer`. |
| Near allocation | `source/MemoryAllocator/NearMemoryArena.cc:31-54` | Finds a free page near the target, within a range, and rejects mappings outside the window. |
| Closure bridge (ARM64) | `source/TrampolineBridge/ClosureTrampolineBridge/arm64/closure-bridge-arm64.cc:84-92` | Reserves stack slots for x0-x30 and q0-q7 (and q8-q31 with `FULL_FLOATING_POINT_REGISTER_PACK`). |
| Closure trampoline | `source/TrampolineBridge/ClosureTrampolineBridge/arm64/ARM64AssemblyClosureTrampoline.cc:38-49` | Loads the entry, stores it, loads the forward bridge, `blr`s it, then `br`s the next hop. |
| DBI bridge | `closure-bridge-arm64.cc:84` | The "closure trampoline reserved" slots are part of the instrumentation contract. |

### 5.2 Contracts and hazards

- **Scratch clobber is part of the ABI of the bridge.** `TMP_REG_0` is modified with the next-hop address (`closure-bridge-arm64.cc:152`). Any relocated instruction that reads that register must be rewritten or the bridge must save it. **V-R**
- **Stack layout must respect alignment and the red zone.** The bridge reserves a fixed frame; adding registers or stack arguments changes offsets. All offsets are hard-coded constants (lines 84-92, 135). **V-R**
- **BTI at bridge entry.** If the process runs with BTI enforcement, an indirect branch into a bridge must land on a `BTI`-compatible instruction. The bridge's first instruction must be a landing pad (`bti c` or a PAC prologue that implies one). **I**, based on the BTI mechanism verified in 1.4.
- **PAC across the bridge.** If the caller signed `LR` with `PACIASP`, the bridge's `BLR` overwrites `LR`; the bridge must preserve the signed `LR` (or authenticate/re-sign) before returning. **I**
- **Re-entrancy.** The bridge calls a C handler; the handler may install or remove hooks. Document that the bridge frame is not a safe point for patching.

---

## 6. Memory patching

### 6.1 Current mechanism

`source/UserMode/ExecMemory/code-patch-tool-posix.cc`:

- Reads `/proc/self/smaps` to learn the current protection of the target pages (`:21`). **V-R**
- Adds `PROT_BTI` and `PROT_MTE` when the platform defines them (`:32-38`). **V-R**
- Detects whether the page has BTI (`:66-68`). **V-R**
- Changes protection with `mprotect`, writes the patch, restores protection, then calls `ClearCache` (`:109-128`). **V-R**

Cache maintenance: `source/UserMode/ExecMemory/clear-cache-tool-all.c` uses the ARM kernel cacheflush syscall `__ARM_NR_cacheflush` (`0x0f0002`, `:74`) on 32-bit, and `dc cvau` / `ic ivau` on ARM64 (`:108, :117`), exposed as `ClearCache` (`:163`). **V-R**

### 6.2 Problems to solve

1. **No thread quiescence.** `ThreadSupport.cpp` and `PlatformThread.cc` are commented out of the build (`CMakeLists.txt:218-219`). Patching is therefore not atomic against threads executing the bytes being overwritten, as `docs/compatibility.md` states ("patching is not atomic against executing threads"). **V-R**
2. **mprotect changes the process-wide page protection.** Another thread executing in the same page can fault while the page is writable or non-executable. A dual mapping (write alias + execute original) or a stop-the-world window is needed.
3. **SELinux.** `mprotect` to writable+executable on a system library may be denied (`execmod` neverallow, `domain.te:1324-1337`), while anonymous executable memory is allowed (`app.te:189`). **V-A + I**
4. **RELRO.** Import hooking writes GOT entries inside `GNU_RELRO`; the existing code preserves RELRO permissions (documented in `docs/compatibility.md`). Any new patch strategy must preserve that property.
5. **16 KB pages.** All `mmap`/`mprotect` addresses and lengths must be multiples of `getpagesize()`, and the RELRO end must be page-aligned (1.2). Dobby already uses `OSMemory::PageSize()` in the near allocator (`NearMemoryArena.cc:32`). Audit result: every OS-level page computation in `source/` and `include/` uses `OSMemory::PageSize()` or `sysconf(_SC_PAGESIZE)`; the only remaining 4 KB constants are ADRP page granularity in the relocators and assemblers, which the Arm architecture fixes at 4 KB and which `AGENTS.md` requires to stay. The patch path reads per-page protection from `/proc/self/smaps`, so it makes no page-size assumption of its own. **V-D + I**
6. **memfd/dual mapping.** bionic permits `memfd_create()` for apps (`linker.cpp:1215-1217`), and Frida has a `process_vm_writev` backend (`gum/backend-linux/gummemory-linux.c:551-563`, fetched from `github.com/frida/frida-gum`). **V-A / V-L** These are candidate strategies, not proven solutions for Dobby.

### 6.3 Recommended patch-strategy interface

```
PatchStrategy:
  probe(target, size) -> supported | denied(code) | unsupported
  begin(target, size) -> PatchHandle
  write(handle, offset, bytes)
  commit(handle)     // cache flush + protection restore
  abort(handle)
```

Implementations, in order of preference:

1. `MprotectStrategy` (current): simple, works where policy allows, racy against threads.
2. `DualMapStrategy`: map a writable alias of the same file/anonymous pages, patch the alias, keep the executable mapping untouched. Needs `memfd`/`MAP_SHARED` semantics and SELinux validation.
3. `ProcessVmWritevStrategy`: write to a stopped process/thread; requires ptrace-like permissions, likely not available in-process.
4. `QuiesceAndPatch`: stop threads with signals, patch, restore. Only if the app can coordinate.

The strategy must be selected by probing, not by API level.

---

## 7. Decoding

### 7.1 Current state

- `source/InstructionRelocation/InstructionPlan.h` defines a small instruction model: `InstructionKind` (`Copy`, `Branch`, `Call`, `Conditional`, `Literal`, `Address`, `Terminal`, `Unsupported`, `ItBlock`) at line 9; fields for size, literal size, target, and effects at lines 15-20. **V-R**
- Thumb decoding: `ThumbWide` (`:128-135`) and `DecodeThumb` (`:131-149`). IT helpers at `:98-126`. **V-R**
- ARM64 decoding is separate and ad hoc inside `ARM64InstructionRelocation.cc` (local structs such as the ADR/ADRP form at `:100` and literal-copy bookkeeping at `:141-147`). **V-R**
- `TargetAnalysis.cpp` rejects `Unsupported` instructions and bounds the patch span (`:85-141`); Thumb IT size is consulted at `:104-106`. **V-R**

### 7.2 Problems

- Bit-mask decoding is easy to get subtly wrong (the earlier emulator tests found a W-literal load emitted as a 64-bit load, per `docs/compatibility.md`).
- Coverage is partial and deny-by-default behavior is not uniform: some classes are copied implicitly rather than classified.
- ITSTATE is handled as a size helper, not as a first-class decoder state.
- Capstone is a test-only dependency (`CMakeLists.txt:474` links `PkgConfig::CAPSTONE` for emulator tests). It must not become a production dependency.

### 7.3 Proposed decoder

- Generate tables from Arm's machine-readable architecture specification, with one row per encoding: mask/match, mnemonic, operand fields, and a **capability record**:
  - `pc_relative` (address / literal / branch), `literal_size`;
  - `writes_pc`, `is_call`;
  - `reads_regs` / `writes_regs` (for the scratch allocator);
  - `it_constraint` (allowed inside IT, starts IT, ends IT);
  - `atomic_group` (exclusive pair, MOPS sequence);
  - `tag_semantics` (MTE);
  - `pac_semantics` (signs/auths with SP or key);
  - `vector_state` (SVE/SME).
- Two front ends: A64 (fixed 4 bytes) and T32/A32 (2/4 bytes, IT state machine).
- Deny by default: an unknown pattern is `Unsupported`, never a blind copy.
- Validate every read of literal data against the readable span before dereferencing (the current code does check overlap at `ARM64InstructionRelocation.cc:184-190`; keep that invariant).

---

## 8. Testing

### 8.1 What exists

| Test | Evidence | What it proves |
| --- | --- | --- |
| ARM64 relocation emulator (Capstone + Unicorn) | `tests/relocation/arm64_emulator_test.cc`, target at `CMakeLists.txt:429` | Differential semantics of relocated code. |
| ARM/Thumb relocation emulator | `tests/relocation/arm_emulator_test.cc`, `CMakeLists.txt:510-520` | Thumb/ARM relocation, IT blocks, literals. |
| Assembler vs LLVM MC | `tests/relocation/check_llvm_encoding.py`, `CMakeLists.txt:498-501` | Encoding correctness. |
| Device runner | `scripts/run-android-tests.py` with `--require-16k`, `--require-bti`, `--require-pac` (per `AGENTS.md`) | On-device behavior and capability gating. |
| CI | `.github/workflows/android-build.yml`, `android-device-tests.yml` | Build matrix; manual device workflow. |

### 8.2 Repository evidence (quoted, not re-run)

From `docs/compatibility.md`:

- 32,960 near/far comparisons on ARM64 with Capstone 5.0.9 + Unicorn 2.1.4, including mutation controls.
- 6,151 valid encodings matched the ARM64 assembler against LLVM MC.
- 4,576 near-placement comparisons in the sanitizer harness.
- "Actual 16 KB page runtime | Not run: available device uses 4 KB".
- "BTI enforcement / PAC hardware | Not run: hardware capabilities unavailable; instruction-hint paths tested only".
- "x86/x86_64 Android runtime | Not run: no matching device".

### 8.3 Gap matrix and proposed additions

Device/emulator matrix (sample, not exhaustive):

| API | Android | ARM64 | ARMv7 | Notes |
| --- | --- | --- | --- | --- |
| 29 | 10 | required | required | oldest supported |
| 33 | 13 | required | required | mid-range sample |
| 35 | 15 | required | required | first 16 KB-capable release |
| 36 | 16 | required | required | current stable |
| 37 | 17 | required | required | newest |

For each cell, run at least: 4 KB and 16 KB page configurations where the image supports it; BTI on/off; PAC on/off; static and shared Dobby; ARM and Thumb.

New tests to add:

1. **IT-block differential fuzzing** (ARM/Thumb): generate IT blocks of length 1-4, relocate, compare register state in Unicorn.
2. **BTI/PAC prologue corpus**: functions starting with `BTI C`, `PACIASP`, `PACIBSP`, and combinations; verify trampoline entry and return.
3. **16 KB emulator/devices**: assert `getpagesize() == 16384`, patch spans crossing page boundaries, RELRO at page end.
4. **RELR/APS2 import fixtures**: ELF files using RELR and APS2, including malformed/truncated inputs (the APS2 fuzzer already covers 10,000 streams).
5. **SELinux denial tests**: record `mprotect` errno on system vs app-owned pages; do not assume success.
6. **Concurrent patch stress**: one thread executing a hot function while another installs/removes a hook; detect crashes and torn instructions.
7. **MOPS/SVE/SMTE deny-path tests**: assert explicit rejection rather than silent corruption.

---

## 9. Deprecation inventory

Every row is something to remove, replace, or explicitly keep. "Status" is what the repository shows today.

| # | Item | Path / evidence | Status | Action |
| --- | --- | --- | --- | --- |
| 1 | x86/x86_64 relocation generators and decoder | `source/InstructionRelocation/x86/...`; `CMakeLists.txt:202` | Built when `PROCESSOR.X86_64 OR PROCESSOR.X86` | Delete after an ARM-only build gate. |
| 2 | x86/x64 emulator tests | `CMakeLists.txt:460-486` | Built for x86/x64 | Delete. |
| 3 | x86 core architecture code | `source/core/arch/x86/cpu-x86.cc` | Present | Delete. |
| 4 | Dummy cache-maintenance files | `source/UserMode/ExecMemory/clear-cache-tool/*-dummy.cc` | Not built; CMake uses `clear-cache-tool-all.c` (`:187, :516`) | Delete. |
| 5 | Unbuilt thread support | `source/UserMode/MultiThreadSupport/ThreadSupport.cpp`; `source/UserMode/Thread/PlatformThread.cc` | Commented out (`CMakeLists.txt:218-219`) | Either implement quiescence or delete the API references. |
| 6 | Legacy relocation tests | `tests/InstructionRelocation/` (C++11) | Outside the supported test path (`AGENTS.md`) | Retire. |
| 7 | Legacy ARM/Thumb relocator | `source/InstructionRelocation/arm/ARMInstructionRelocation.cc` | Active, IT support is a subset | Replace with the policy engine in section 10. |
| 8 | Ad hoc ARM64 relocator | `source/InstructionRelocation/arm64/ARM64InstructionRelocation.cc` | Active | Refactor onto the same policy engine. |
| 9 | `FunctionWrapper` plugin | `CMakeLists.txt:224-225` | Configure fails with `FATAL_ERROR` | Remove the option and docs. |
| 10 | x86 references in docs and presets | `docs/`, build scripts | Present | Update to ARM/ARM64 only. |
| 11 | Fixed scratch register assumption | `TMP_REG_0` at `assembler-arm64.h:36`, `assembler-arm.h:32` | Global constant | Replace with per-site allocation. |
| 12 | RELR import path | `source/ModuleImport.cpp` (`ValidateRelr`) | Parsed and validated; RELR cannot name imports | Covered by the `libdobby_test_relr.so` fixture. |

**Keep**: the public C API in `include/dobby.h` (C-compatible), SymbolResolver and LinkerLoadCallback plugins, ARM and ARM64 relocation, the APS2 parser, the 16 KB ELF alignment flags, and the Capstone/Unicorn test harness (test-only).

---

## 10. Proposed architecture and roadmap

### 10.1 Target layering

```
include/dobby.h                      public C API (unchanged surface, ARM-only impl)
        |
source/api/                          ModernAPI, HookLifecycle, DobbyError
        |
source/elf/                          ModuleImport, namespaces, REL/RELA/RELR/APS2, module pinning
        |
source/memory/                       PatchStrategy (mprotect | dual-map | quiesce), cache flush
        |
source/bridge/                       near trampoline, far trampoline, closure bridge, DBI
        |
source/relocate/                     RelocationPolicy + planner (per instruction)
        |
source/decode/                       A64 decoder, T32/A32 decoder + IT state machine
        |
source/codegen/                      A64 emitter, T32 emitter, scratch allocator
        |
source/platform/                     page size, HWCAP (BTI/PAC/MTE), SELinux probe, linker info
```

Invariants enforced at the planner level:

1. The patch span ends on an instruction boundary.
2. An IT block is either fully inside or fully outside the span.
3. A trampoline entry is a valid BTI landing pad whenever the target was BTI-protected.
4. Every PAC sign has a matching authentication on every path.
5. No scratch register is live at the point it is clobbered.
6. Every address and length passed to `mmap`/`mprotect` is page-aligned with the runtime page size.
7. Unknown encodings are rejected, never copied blindly.

### 10.2 Roadmap

| Phase | Deliverable | Exit criteria |
| --- | --- | --- |
| **P0** ARM-only baseline | Remove x86/x64 from CMake; delete rows 1-4, 9-10 of section 9; CI builds ARM64 + ARMv7 only. | Clean build on both ABIs; no dead-source references. |
| **P1** Decoder and policy engine | Generated A64/T32 tables with capability records; IT state machine; deny-by-default. | Every instruction used in the emulator corpus is classified; unknown -> `Unsupported`. |
| **P2** ARM64 relocator rewrite | Policy-driven planner, scratch allocator, BTI/PAC-aware prologue, literal pools. | BTI/PAC prologue corpus passes on hardware with BTI/PAC; 32,960-comparison harness still passes. |
| **P3** ARM32 relocator rewrite | Full IT-block handling, mode switching, literal pools. | IT fuzz differential passes; no subset caveat in `docs/compatibility.md`. |
| **P4** Memory and ELF hardening | Patch-strategy probe, 16 KB audit, RELR import support, SELinux tests. | 16 KB device/emulator run; RELR fixture; documented errno behavior on system pages. Progress: 16 KB audit and RELR fixture done; the 16 KB run and SELinux tests need a 16 KB device and OEM policy coverage. |
| **P5** Verification matrix | API 29/33/35/36/37 x ARM64/ARMv7 x static/shared x BTI/PAC/16 KB; concurrency stress. | Matrix green or each failure documented with a device capability reason. |

### 10.3 Main risks

- **BTI/PAC correctness on hardware** is unproven today; the hint paths are not the same as enforcement.
- **SELinux variability** across OEMs can make a strategy work on one device and fail on another.
- **16 KB** invalidates any hidden 4 KB assumption; the audit must be mechanical (grep for `4096`, `0x1000`, `PAGE_SIZE`).
- **32-bit lifetime** is uncertain; keep ARMv7 working but do not let it block ARM64 architecture improvements.
- **Scope creep into x86** must be prevented by the build gate, not by discipline.

---

## Source list

**Repository (Dobby)**

- `AGENTS.md`
- `include/dobby.h`
- `CMakeLists.txt`
- `docs/compatibility.md`
- `source/InstructionRelocation/InstructionPlan.h`
- `source/InstructionRelocation/arm/ARMInstructionRelocation.cc`
- `source/InstructionRelocation/arm64/ARM64InstructionRelocation.cc`
- `source/TargetAnalysis.cpp`
- `source/InterceptRouting/InterceptRouting.cpp`
- `source/MemoryAllocator/NearMemoryArena.cc`
- `source/ModuleImport.cpp`
- `source/PluginSupport/PackedRelocations.h`
- `source/UserMode/ExecMemory/code-patch-tool-posix.cc`
- `source/UserMode/ExecMemory/clear-cache-tool-all.c`
- `source/TrampolineBridge/ClosureTrampolineBridge/arm64/closure-bridge-arm64.cc`
- `source/TrampolineBridge/ClosureTrampolineBridge/arm64/ARM64AssemblyClosureTrampoline.cc`
- `source/core/modules/assembler/assembler-arm64.h`
- `source/core/modules/assembler/assembler-arm.h`
- `source/core/modules/codegen/codegen-arm64.cc`
- `tests/relocation/arm64_emulator_test.cc`
- `tests/relocation/arm_emulator_test.cc`
- `tests/relocation/check_llvm_encoding.py`

**AOSP / bionic (main branch, fetched 2026-12-23)**

- `https://android.googlesource.com/platform/bionic/+/refs/heads/main/android-changes-for-ndk-developers.md`
- `https://android.googlesource.com/platform/bionic/+/refs/heads/main/linker/linker.cpp`
- `https://android.googlesource.com/platform/bionic/+/refs/heads/main/linker/linker_phdr.cpp`
- `https://android.googlesource.com/platform/bionic/+/refs/heads/main/linker/linker_phdr_16kib_compat.cpp`
- `https://android.googlesource.com/platform/bionic/+/refs/heads/main/linker/linker_relocate.cpp`
- `https://android.googlesource.com/platform/bionic/+/refs/heads/main/linker/linker_soinfo.h`
- `https://android.googlesource.com/platform/bionic/+/refs/heads/main/linker/linker_note_gnu_property.cpp`
- `https://android.googlesource.com/platform/system/sepolicy/+/refs/heads/main/private/domain.te`
- `https://android.googlesource.com/platform/system/sepolicy/+/refs/heads/main/private/app.te`

**Android developer documentation**

- 16 KB page sizes: `https://developer.android.com/guide/practices/page-sizes`
- Supported ABIs: `https://developer.android.com/ndk/guides/abis`
- 64-bit requirement: `https://developer.android.com/google/play/requirements/64-bit`
- Android 16 behavior changes: `https://developer.android.com/about/versions/16/behavior-changes-all`
- Android 17: `https://developer.android.com/about/versions/17`

**Arm / LLVM / Linux kernel**

- AArch64 ELF ABI (AAELF64): `https://github.com/ARM-software/abi-aa/blob/main/aaelf64/aaelf64.rst`
- Arm Architecture Reference Manual DDI 0487: `https://developer.arm.com/documentation/ddi0487/latest/` (not machine-retrievable; section numbers marked U)
- LLVM AArch64 BTI test: `https://raw.githubusercontent.com/llvm/llvm-project/main/llvm/test/MC/AArch64/armv8.5a-bti.s`
- LLVM AArch64 MOPS tests: `llvm/test/MC/AArch64/arm-mops-go.s` (directory listing verified; file not fetched)
- Linux kernel PAC: `https://docs.kernel.org/arch/arm64/pointer-authentication.html`
- Linux kernel MTE: `https://docs.kernel.org/arch/arm64/memory-tagging-extension.html`

**Comparison projects (consulted for design, not copied)**

- Frida: `https://github.com/frida/frida-gum` (`gum/arch-arm64/gumarm64relocator.c`, `gum/gummemory.c`, `gum/backend-linux/gummemory-linux.c`)
- ShadowHook: `https://github.com/bytedance/android-inline-hook` (`shadowhook/src/main/cpp/arch/arm64/sh_a64.c`, `sh_inst.c`)
- Upstream Dobby: `https://github.com/jmpews/Dobby`