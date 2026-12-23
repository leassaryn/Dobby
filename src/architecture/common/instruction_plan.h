#pragma once
#include "dobby.h"
#include <cstdint>
#include <cstring>
#include <bit>

// Shared semantic vocabulary. Unknown register effects are explicit, never inferred as empty.
namespace dobby {
enum class InstructionKind { Copy, Branch, Call, Conditional, Literal, Address, Terminal, Unsupported, ItBlock };
struct Instruction {
  uintptr_t pc = 0;
  uintptr_t target = 0;
  uint64_t reads = 0, writes = 0;
  uint32_t bits = 0;
  uint8_t size = 0, literal_size = 0;
  InstructionKind kind = InstructionKind::Copy;
  bool effects_known = false;
};
inline int64_t Signed(uint64_t value, unsigned width) {
  const uint64_t sign = uint64_t{1} << (width - 1);
  return static_cast<int64_t>(value ^ sign) - static_cast<int64_t>(sign);
}
inline Instruction DecodeArm64(uint32_t word, uintptr_t pc) {
  Instruction i;
  i.pc = pc;
  i.bits = word;
  i.size = 4;
  const unsigned rd = word & 31;
  if ((word & 0x7c000000U) == 0x14000000U) {
    i.kind = word & 0x80000000U ? InstructionKind::Call : InstructionKind::Branch;
    i.target = pc + Signed(word & 0x03ffffffU, 26) * 4;
    i.effects_known = true;
    i.writes = i.kind == InstructionKind::Call ? uint64_t{1} << 30 : 0;
  } else if ((word & 0xff000010U) == 0x54000000U || (word & 0x7e000000U) == 0x34000000U ||
             (word & 0x7e000000U) == 0x36000000U) {
    i.kind = InstructionKind::Conditional;
    const bool test = (word & 0x7e000000U) == 0x36000000U;
    i.target = pc + Signed((word >> 5) & (test ? 0x3fff : 0x7ffff), test ? 14 : 19) * 4;
    i.effects_known = true;
    if ((word & 0xff000010U) != 0x54000000U)
      i.reads = rd == 31 ? 0 : uint64_t{1} << rd;
  } else if ((word & 0x3b000000U) == 0x18000000U) {
    i.kind = InstructionKind::Literal;
    i.target = pc + Signed((word >> 5) & 0x7ffff, 19) * 4;
    const unsigned opc = word >> 30;
    i.literal_size = word & (1U << 26) ? (opc == 3 ? 0 : 4U << opc) : (opc == 1 ? 8 : opc == 3 ? 0 : 4);
    if ((word & (1U << 26)) && opc == 3)
      i.kind = InstructionKind::Unsupported;
    i.effects_known = true;
    if (!(word & (1U << 26)) && opc != 3)
      i.writes = rd == 31 ? 0 : uint64_t{1} << rd;
  } else if ((word & 0x1f000000U) == 0x10000000U) {
    i.kind = InstructionKind::Address;
    const int64_t imm = Signed(((word >> 5) & 0x7ffff) * 4 + ((word >> 29) & 3), 21);
    i.target = word & 0x80000000U ? (pc & ~uintptr_t{4095}) + imm * 4096 : pc + imm;
    i.effects_known = true;
    i.writes = uint64_t{1} << rd;
  } else if ((word & 0xfffffc1fU) == 0xd65f0000U || (word & 0xfffffc1fU) == 0xd61f0000U || word == 0xd65f0bffU ||
             word == 0xd65f0fffU) {
    i.kind = InstructionKind::Terminal;
    i.effects_known = true;
    // RETAA/RETAB authenticate LR; plain RET/BR read Rn (RET defaults to X30).
    const unsigned rn = (word >> 5) & 31;
    i.reads = word == 0xd65f0bffU || word == 0xd65f0fffU ? uint64_t{1} << 30 : rn == 31 ? 0 : uint64_t{1} << rn;
  } else if ((word & 0x1f000000U) == 0x11000000U) {
    // Rd 31 is SP, except when the S bit makes it ZR.
    i.effects_known = true;
    i.reads = uint64_t{1} << ((word >> 5) & 31);
    i.writes = (word & 0x20000000U) && rd == 31 ? 0 : uint64_t{1} << rd;
  }
  if (!i.effects_known) {
    // Capability records for the common prologue shapes. Kind is never changed here,
    // so relocation dispatch stays exactly as before; only effects become provable.
    const unsigned rn = (word >> 5) & 31;
    const unsigned rt2 = (word >> 10) & 31;
    if ((word & 0x3e000000U) == 0x28000000U) {
      // STP/LDP (GPR; bit 26 V excludes SIMD) with signed offset, pre- or post-index.
      const bool load = word & 0x00400000U;
      const unsigned mode = (word >> 23) & 3;
      const uint64_t pair = (rd == 31 ? 0 : uint64_t{1} << rd) | (rt2 == 31 ? 0 : uint64_t{1} << rt2);
      i.effects_known = true;
      i.reads = uint64_t{1} << rn;
      if (load)
        i.writes = pair;
      else
        i.reads |= pair;
      if (mode == 1 || mode == 3)
        i.writes |= uint64_t{1} << rn;
    } else if ((word & 0x3f000000U) == 0x39000000U) {
      // LDR/STR (immediate), GPR only (bit 26 V excludes SIMD). opc 00 stores;
      // 01/10/11 load unsigned/signed variants. Size 11 with opc 10 is PRFM,
      // whose Rt field is a prefetch operation, not a register.
      const bool load = (word & 0x00c00000U) != 0;
      const bool prefetch = (word & 0xc0000000U) == 0xc0000000U && (word & 0x00c00000U) == 0x00800000U;
      const uint64_t rt = rd == 31 || prefetch ? 0 : uint64_t{1} << rd;
      i.effects_known = true;
      i.reads = uint64_t{1} << rn;
      if (load)
        i.writes = rt;
      else if (!prefetch)
        i.reads |= rt;
    } else if ((word & 0x3f200000U) == 0x38000000U) {
      // LDR/STR (immediate, unscaled or pre/post-index), GPR only. Same opc and
      // PRFM rules as the unsigned-offset form; mode bits 11-10 select writeback.
      // Bit 21 excludes the atomic memory operations, which share the class.
      const bool load = (word & 0x00c00000U) != 0;
      const bool prefetch = (word & 0xc0000000U) == 0xc0000000U && (word & 0x00c00000U) == 0x00800000U;
      const unsigned mode = (word >> 10) & 3;
      const uint64_t rt = rd == 31 || prefetch ? 0 : uint64_t{1} << rd;
      i.effects_known = true;
      i.reads = uint64_t{1} << rn;
      if (load)
        i.writes = rt;
      else if (!prefetch)
        i.reads |= rt;
      if (mode == 1 || mode == 3)
        i.writes |= uint64_t{1} << rn;
    } else if ((word & 0x3f000000U) == 0x08000000U && (!(word & 0x00200000U) || ((word >> 10) & 0x1f) != 0x1f)) {
      // Load/store exclusive: LDXR/STXR, LDAR/STLR, LDXP/STXP and the acquire/
      // release variants. Bit 22 selects load, bit 21 the pair form. The CAS/CASP
      // family shares the class but fixes bits 14-10 to 11111, so a pair whose Rt2
      // is 31 is left unclassified rather than guessed.
      const bool load = word & 0x00400000U;
      const bool pair = word & 0x00200000U;
      const unsigned rs = (word >> 16) & 31;
      const unsigned rt2 = (word >> 10) & 31;
      const uint64_t rt_pair = (rd == 31 ? 0 : uint64_t{1} << rd) | (pair && rt2 != 31 ? uint64_t{1} << rt2 : 0);
      i.effects_known = true;
      i.reads = uint64_t{1} << rn;
      if (load)
        i.writes = rt_pair;
      else {
        i.reads |= rt_pair;
        i.writes = rs == 31 ? 0 : uint64_t{1} << rs;
      }
    } else if ((word & 0x1f000000U) == 0x1b000000U) {
      // MADD/MSUB (and the MUL/MNEG aliases): three sources, every 31 operand is ZR.
      // UMULH/SMULH share the class but ignore the Ra field.
      const unsigned rm = (word >> 16) & 31;
      const unsigned ra = (word >> 10) & 31;
      const bool has_addend = !(word & 0x00400000U);
      i.effects_known = true;
      i.reads = (rn == 31 ? 0 : uint64_t{1} << rn) | (rm == 31 ? 0 : uint64_t{1} << rm) |
                (has_addend && ra != 31 ? uint64_t{1} << ra : 0);
      i.writes = rd == 31 ? 0 : uint64_t{1} << rd;
    } else if ((word & 0x7fe00800U) == 0x1ac00800U) {
      // UDIV/SDIV (bit 11 separates them from CRC32 and the MTE/PAuth forms). Every 31 operand is ZR.
      const unsigned rm = (word >> 16) & 31;
      i.effects_known = true;
      i.reads = (rn == 31 ? 0 : uint64_t{1} << rn) | (rm == 31 ? 0 : uint64_t{1} << rm);
      i.writes = rd == 31 ? 0 : uint64_t{1} << rd;
    } else if ((word & 0x7fe00000U) == 0x5ac00000U) {
      // Data-processing (1 source): RBIT/REV16/REV/REV32/CLZ/CLS. 31 is ZR.
      i.effects_known = true;
      i.reads = rn == 31 ? 0 : uint64_t{1} << rn;
      i.writes = rd == 31 ? 0 : uint64_t{1} << rd;
    } else if ((word & 0x1fe00000U) == 0x1a400000U) {
      // Conditional compare: CCMP/CCMN. Rn is read; the Rm field is a register only
      // when bit 11 is clear (otherwise it is an immediate). Flags are not GPRs.
      const unsigned rm = (word >> 16) & 31;
      i.effects_known = true;
      i.reads = (rn == 31 ? 0 : uint64_t{1} << rn) | ((word & 0x800U) || rm == 31 ? 0 : uint64_t{1} << rm);
    } else if ((word & 0xfff00000U) == 0xd5300000U) {
      // MRS copies a system register into Rt. 31 is ZR.
      i.effects_known = true;
      i.writes = rd == 31 ? 0 : uint64_t{1} << rd;
    } else if ((word & 0xfff00000U) == 0xd5100000U) {
      // MSR (register) reads Rt; the immediate forms leave Rt as 31. 31 is ZR.
      i.effects_known = true;
      i.reads = rd == 31 ? 0 : uint64_t{1} << rd;
    } else if ((word & 0x3f200c00U) == 0x38200800U) {
      // LDR/STR (register offset), GPR only; same opc and PRFM rules as above.
      const bool load = (word & 0x00c00000U) != 0;
      const bool prefetch = (word & 0xc0000000U) == 0xc0000000U && (word & 0x00c00000U) == 0x00800000U;
      const unsigned rm = (word >> 16) & 31;
      const uint64_t rt = rd == 31 || prefetch ? 0 : uint64_t{1} << rd;
      i.effects_known = true;
      i.reads = (uint64_t{1} << rn) | (rm == 31 ? 0 : uint64_t{1} << rm);
      if (load)
        i.writes = rt;
      else if (!prefetch)
        i.reads |= rt;
    } else if ((word & 0x7fe0ffe0U) == 0x2a0003e0U || (word & 0xffe0ffe0U) == 0xaa0003e0U) {
      // MOV (register), the ORR Rd, ZR, Rm alias.
      const unsigned rm = (word >> 16) & 31;
      i.effects_known = true;
      i.reads = rm == 31 ? 0 : uint64_t{1} << rm;
      i.writes = rd == 31 ? 0 : uint64_t{1} << rd;
    } else if ((word & 0x7f800000U) == 0x52800000U || (word & 0x7f800000U) == 0x12800000U) {
      // MOVZ / MOVN.
      i.effects_known = true;
      i.writes = rd == 31 ? 0 : uint64_t{1} << rd;
    } else if ((word & 0x7f800000U) == 0x72800000U) {
      // MOVK reads and updates the same register.
      i.effects_known = true;
      i.reads = rd == 31 ? 0 : uint64_t{1} << rd;
      i.writes = i.reads;
    } else if ((word & 0x1f200000U) == 0x0b200000U) {
      // ADD/SUB (extended register): Rn/Rd 31 is SP (ZR for Rd when S=1), Rm 31 is ZR.
      const unsigned rm = (word >> 16) & 31;
      i.effects_known = true;
      i.reads = (uint64_t{1} << rn) | (rm == 31 ? 0 : uint64_t{1} << rm);
      i.writes = rd == 31 && (word & 0x20000000U) ? 0 : uint64_t{1} << rd;
    } else if ((word & 0x1f000000U) == 0x0b000000U) {
      // ADD/SUB (shifted register), including the NEG alias: every 31 operand is ZR,
      // except that Rd 31 without the S bit is SP.
      const unsigned rm = (word >> 16) & 31;
      i.effects_known = true;
      i.reads = (rn == 31 ? 0 : uint64_t{1} << rn) | (rm == 31 ? 0 : uint64_t{1} << rm);
      i.writes = rd == 31 && (word & 0x20000000U) ? 0 : uint64_t{1} << rd;
    } else if ((word & 0x1f800000U) == 0x12000000U) {
      // Logical (immediate): AND/ORR/EOR/ANDS. Rn/Rd 31 is ZR.
      i.effects_known = true;
      i.reads = rn == 31 ? 0 : uint64_t{1} << rn;
      i.writes = rd == 31 ? 0 : uint64_t{1} << rd;
    } else if ((word & 0x1f800000U) == 0x13000000U) {
      // Bitfield: SBFM/BFM/UBFM (aliases SBFX/BFXIL/UBFX and LSL/LSR/ASR). The
      // destination bits outside the field are preserved, so Rd is read too. 31 is ZR.
      const uint64_t destination = rd == 31 ? 0 : uint64_t{1} << rd;
      i.effects_known = true;
      i.reads = (rn == 31 ? 0 : uint64_t{1} << rn) | destination;
      i.writes = destination;
    } else if ((word & 0x1f800000U) == 0x13800000U) {
      // EXTR reads both sources; every 31 operand is ZR.
      const unsigned rm = (word >> 16) & 31;
      i.effects_known = true;
      i.reads = (rn == 31 ? 0 : uint64_t{1} << rn) | (rm == 31 ? 0 : uint64_t{1} << rm);
      i.writes = rd == 31 ? 0 : uint64_t{1} << rd;
    } else if ((word & 0x1fe00000U) == 0x1a800000U) {
      // Conditional select: CSEL/CSINC/CSINV/CSNEG (and CSET/CSETM). Every 31 operand is ZR.
      const unsigned rm = (word >> 16) & 31;
      i.effects_known = true;
      i.reads = (rn == 31 ? 0 : uint64_t{1} << rn) | (rm == 31 ? 0 : uint64_t{1} << rm);
      i.writes = rd == 31 ? 0 : uint64_t{1} << rd;
    } else if ((word & 0x1fe00000U) == 0x1a000000U) {
      // Add/subtract with carry: ADC/ADCS/SBC/SBCS. Every 31 operand is ZR.
      const unsigned rm = (word >> 16) & 31;
      i.effects_known = true;
      i.reads = (rn == 31 ? 0 : uint64_t{1} << rn) | (rm == 31 ? 0 : uint64_t{1} << rm);
      i.writes = rd == 31 ? 0 : uint64_t{1} << rd;
    } else if ((word & 0x1f000000U) == 0x0a000000U) {
      // Logical (shifted register): AND/BIC/ORR/ORN/EOR/EON. Rn/Rd 31 is ZR.
      const unsigned rm = (word >> 16) & 31;
      i.effects_known = true;
      i.reads = (rn == 31 ? 0 : uint64_t{1} << rn) | (rm == 31 ? 0 : uint64_t{1} << rm);
      i.writes = rd == 31 ? 0 : uint64_t{1} << rd;
    } else if ((word & 0xfffff01fU) == 0xd503201fU) {
      // HINT space. NOP and BTI have no GPR effect, but pointer authentication
      // reads its source and modifier, so record those explicitly.
      i.effects_known = true;
      if (word == 0xd503233fU || word == 0xd503237fU || word == 0xd50323bfU || word == 0xd50323ffU) {
        // PACIASP/PACIBSP/AUTIASP/AUTIBSP sign LR with SP.
        i.reads = (uint64_t{1} << 30) | (uint64_t{1} << 31);
        i.writes = uint64_t{1} << 30;
      } else if (word == 0xd503211fU || word == 0xd503215fU || word == 0xd503219fU || word == 0xd50321dfU) {
        // PACIA1716/PACIB1716/AUTIA1716/AUTIB1716 sign X17 with X16.
        i.reads = (uint64_t{1} << 16) | (uint64_t{1} << 17);
        i.writes = uint64_t{1} << 17;
      }
    }
  }
  return i;
}
inline Instruction DecodeArm(uint32_t word, uintptr_t pc) {
  Instruction i;
  i.pc = pc;
  i.bits = word;
  i.size = 4;
  const unsigned rd = (word >> 12) & 15, rn = (word >> 16) & 15, rm = word & 15, rs = (word >> 8) & 15;
  // Condition 1111 marks the unconditional / Advanced SIMD space, which is not
  // modelled here; leaving it unclassified is safer than misreading it.
  const bool conditional = (word >> 28) != 15;
  if ((word & 0x0e000000U) == 0x0a000000U) {
    i.kind = word & 0x01000000 ? InstructionKind::Call : InstructionKind::Branch;
    i.target = pc + 8 + Signed(word & 0xffffff, 24) * 4;
    if ((word >> 28) != 14 && i.kind == InstructionKind::Branch)
      i.kind = InstructionKind::Conditional;
  } else if ((word & 0x0f3f0000U) == 0x051f0000U) {
    i.kind = InstructionKind::Literal;
    i.literal_size = word & (1U << 22) ? 1 : 4;
    i.target = pc + 8 + ((word & 0x00800000) ? int64_t(word & 4095) : -int64_t(word & 4095));
    i.effects_known = true;
    i.writes = uint64_t{1} << rd;
  } else if ((word & 0x0fff0000U) == 0x028f0000U || (word & 0x0fff0000U) == 0x024f0000U) {
    const uint32_t immediate = std::rotr(word & 255, int((word >> 8) & 15) * 2);
    i.kind = InstructionKind::Address;
    i.target = (word & 0x00800000U) ? pc + 8 + immediate : pc + 8 - immediate;
    i.effects_known = true;
    i.writes = uint64_t{1} << rd;
  } else if ((word & 0x0ffffff0U) == 0x012fff10U) {
    i.kind = InstructionKind::Terminal;
    i.effects_known = true;
    i.reads = uint64_t{1} << rm;
  } else if (conditional && ((word & 0x0ff00000U) == 0x03000000U || (word & 0x0ff00000U) == 0x03400000U)) {
    // MOVW/MOVT: MOVT preserves the low half, so it reads Rd as well as writing it.
    i.effects_known = true;
    i.writes = uint64_t{1} << rd;
    if ((word & 0x0ff00000U) == 0x03400000U)
      i.reads = uint64_t{1} << rd;
  } else if (conditional && (word & 0x0f000ff0U) == 0x01000f90U) {
    // Synchronization primitives: LDREX/STREX and the byte, halfword and double
    // variants. Bits 15:12 are loaded (LDREX) or receive the status (STREX);
    // bits 3:0 hold the stored value. The double forms transfer a register pair.
    const unsigned operation = (word >> 20) & 15;
    const bool load = word & 0x00100000U;
    i.effects_known = true;
    i.reads = uint64_t{1} << rn;
    if (load) {
      i.writes = uint64_t{1} << rd;
      if (operation == 0xb) // LDREXD
        i.writes |= uint64_t{1} << ((rd + 1) & 15);
    } else {
      i.reads |= uint64_t{1} << rm;
      if (operation == 0xa) // STREXD
        i.reads |= uint64_t{1} << ((rm + 1) & 15);
      i.writes = uint64_t{1} << rd;
    }
  } else if (conditional && (word & 0x0c000000U) == 0x04000000U && (word & 0x90U) != 0x90U &&
             !((word & 0x02000000U) && (word & 0x10U))) {
    // Register offset with bit 4 set is the media/packing group, not LDR/STR.
    // Single data transfer: LDR/STR (immediate or register offset).
    const bool pre = word & 0x01000000U;
    const bool writeback = !pre || (word & 0x00200000U);
    const bool load = word & 0x00100000U;
    i.effects_known = true;
    i.reads = (uint64_t{1} << rn) | (load ? 0 : uint64_t{1} << rd);
    if (load)
      i.writes = uint64_t{1} << rd;
    if (writeback)
      i.writes |= uint64_t{1} << rn;
    if (word & 0x02000000U)
      i.reads |= uint64_t{1} << rm;
  } else if (conditional && (word & 0x0e000000U) == 0x08000000U) {
    // Block transfer: LDM/STM, including the PUSH/POP aliases.
    const bool load = word & 0x00100000U;
    const bool writeback = word & 0x00200000U;
    const uint64_t list = word & 0xffff;
    i.effects_known = true;
    i.reads = uint64_t{1} << rn;
    if (load) {
      i.writes = list;
      if (writeback)
        i.writes |= uint64_t{1} << rn;
    } else {
      i.reads |= list;
      if (writeback)
        i.writes = uint64_t{1} << rn;
    }
  } else if (conditional && (word & 0x0e000010U) == 0x00000010U && (word & 0xf0U) != 0x10U) {
    // Extra load/store and the multiply/swap space. Register-shift data
    // processing (bits 7:4 == 0001) is excluded and handled below.
    if (word & 0x60) {
      const bool immediate = word & 0x00400000U;
      const bool pre = word & 0x01000000U;
      const bool writeback = !pre || (word & 0x00200000U);
      const bool load = word & 0x00100000U;
      const unsigned op = (word >> 5) & 3;
      if (op == 1 || load) {
        // Extra load/store: LDRH/STRH/LDRSB/LDRSH.
        i.effects_known = true;
        i.reads = uint64_t{1} << rn;
        if (!immediate)
          i.reads |= uint64_t{1} << rm;
        if (load)
          i.writes = uint64_t{1} << rd;
        else
          i.reads |= uint64_t{1} << rd;
        if (writeback)
          i.writes |= uint64_t{1} << rn;
      } else if ((word & 0xc0U) == 0xc0U && (word & 0x10U)) {
        // LDRD/STRD: bits 7:4 are 1101 (load) or 1111 (store), so op selects the
        // direction. The transfer covers Rt and Rt+1.
        const uint64_t first = uint64_t{1} << rd;
        const uint64_t second = uint64_t{1} << ((rd + 1) & 15);
        i.effects_known = true;
        i.reads = uint64_t{1} << rn;
        if (!immediate)
          i.reads |= uint64_t{1} << rm;
        if (op == 2)
          i.writes = first | second;
        else
          i.reads |= first | second;
        if (writeback)
          i.writes |= uint64_t{1} << rn;
      }
    } else if ((word & 0x0fc000f0U) == 0x00000090U) {
      // MUL/MLA: Rd = Rm * Rs (+ Ra). Unlike data processing, Rd is bits 19:16
      // and Ra bits 15:12.
      const unsigned md = (word >> 16) & 15, ma = (word >> 12) & 15;
      i.effects_known = true;
      i.reads = (uint64_t{1} << rm) | (uint64_t{1} << rs);
      if (word & 0x00200000U)
        i.reads |= uint64_t{1} << ma;
      i.writes = uint64_t{1} << md;
    } else if ((word & 0x0f8000f0U) == 0x00800090U) {
      // Long multiply: RdHi:RdLo = Rm * Rs (+ RdHi:RdLo).
      i.effects_known = true;
      i.reads = (uint64_t{1} << rm) | (uint64_t{1} << rs);
      if (word & 0x00200000U)
        i.reads |= (uint64_t{1} << rd) | (uint64_t{1} << rn);
      i.writes = (uint64_t{1} << rd) | (uint64_t{1} << rn);
    } else if ((word & 0x0fb00ff0U) == 0x01000090U) {
      // SWP/SWPB: Rd = [Rn]; [Rn] = Rm.
      i.effects_known = true;
      i.reads = (uint64_t{1} << rn) | (uint64_t{1} << rm);
      i.writes = uint64_t{1} << rd;
    }
  } else if (conditional && (word & 0x0c000000U) == 0x00000000U) {
    // Data processing, excluding the miscellaneous encodings that share the
    // space (multiply, extra load/store, MRS/MSR, BX/BLX, BKPT, MOVW/MOVT).
    const bool immediate = word & 0x02000000U;
    const unsigned opcode = (word >> 21) & 0xf;
    const bool test = opcode >= 8 && opcode <= 11;
    const bool misc = (word & 0x0e000090U) == 0x00000090U || (word & 0x0fbf0fffU) == 0x010f0000U ||
                      (word & 0x0fb0fff0U) == 0x0120f000U || (word & 0x0ffffff0U) == 0x012fff10U ||
                      (word & 0x0ffffff0U) == 0x012fff30U || (word & 0x0ff000f0U) == 0x01200070U ||
                      (immediate && !(word & 0x00100000U) && opcode >= 8 && opcode <= 11) ||
                      (!immediate && (word & 0x90) != 0 && (word & 0xf0U) != 0x10U);
    if (!misc) {
      const bool unary = opcode == 13 || opcode == 15;
      const bool register_shift = !immediate && (word & 0x10);
      i.effects_known = true;
      if (!unary)
        i.reads |= uint64_t{1} << rn;
      if (!immediate)
        i.reads |= uint64_t{1} << rm;
      if (register_shift)
        i.reads |= uint64_t{1} << rs;
      if (!test)
        i.writes = uint64_t{1} << rd;
    }
  }
  if ((i.kind == InstructionKind::Literal || i.kind == InstructionKind::Address) && (word >> 28) != 14)
    i.kind = InstructionKind::Unsupported;
  if ((word & 0xfe000000U) == 0xfa000000U)
    i.kind = InstructionKind::Unsupported;
  return i;
}
// Position-independent narrow encodings that can retain their original ITSTATE.
// Do not accept PC-relative operands, branches, system instructions or wide encodings.
inline bool ThumbItCopyable(uint16_t word) {
  return (word & 0xc000) == 0 ||      // Immediate shifts, low-register ADD/SUB, MOV/CMP/ADD/SUB immediate.
         (word & 0xfc00) == 0x4000 || // Low-register data processing (including flag-setting comparisons).
         (word & 0xf000) == 0x9000 || // SP-relative word loads/stores.
         (word & 0xf800) == 0xa800;   // ADD low register, SP, immediate.
}
// A supported IT block is indivisible. Return zero if any member needs rewriting.
inline size_t ThumbItSize(const void *bytes, size_t available) {
  if (available < 2)
    return 0;
  uint16_t it;
  memcpy(&it, bytes, 2);
  if ((it & 0xff00) != 0xbf00 || !(it & 15) || ((it >> 4) & 15) >= 14)
    return 0;
  unsigned state = it & 255;
  size_t size = 2;
  do {
    if (size + 2 > available)
      return 0;
    uint16_t member;
    memcpy(&member, static_cast<const uint8_t *>(bytes) + size, 2);
    if (!ThumbItCopyable(member))
      return 0;
    size += 2;
    state = (state & 7) ? ((state & 0xe0) | ((state << 1) & 0x1f)) : 0;
  } while (state);
  return size;
}
inline bool ThumbWide(uint16_t word) {
  return (word & 0xf800) >= 0xe800;
}
inline Instruction DecodeThumb(uint32_t word, uintptr_t pc) {
  Instruction i;
  i.pc = pc;
  i.bits = word;
  const uint16_t low = word;
  const uint16_t high = word >> 16;
  i.size = ThumbWide(low) ? 4 : 2;
  if (i.size == 2) {
    if (((low & 0xff00) == 0xbf00 && (low & 15)) || (low & 0xff00) == 0xde00 || (low & 0xff00) == 0xdf00) {
      i.kind = InstructionKind::Unsupported;
    } else if ((low & 0xf800) == 0xe000) {
      i.kind = InstructionKind::Branch;
      i.target = pc + 4 + Signed(low & 0x7ff, 11) * 2;
    } else if ((low & 0xf000) == 0xd000) {
      i.kind = InstructionKind::Conditional;
      i.target = pc + 4 + Signed(low & 255, 8) * 2;
    } else if ((low & 0xf500) == 0xb100) {
      // CBZ/CBNZ.
      i.kind = InstructionKind::Conditional;
      i.target = pc + 4 + (((low >> 9) & 1) << 6 | ((low >> 3) & 0x1f)) * 2;
      i.effects_known = true;
      i.reads = uint64_t{1} << (low & 7);
    } else if ((low & 0xf800) == 0x4800) {
      i.kind = InstructionKind::Literal;
      i.target = ((pc + 4) & ~uintptr_t{3}) + (low & 255) * 4;
      i.literal_size = 4;
      i.effects_known = true;
      i.writes = uint64_t{1} << ((low >> 8) & 7);
    } else if ((low & 0xf800) == 0xa000) {
      i.kind = InstructionKind::Address;
      i.target = ((pc + 4) & ~uintptr_t{3}) + (low & 255) * 4;
      i.effects_known = true;
      i.writes = uint64_t{1} << ((low >> 8) & 7);
    } else if ((low & 0xff87) == 0x4700) {
      i.kind = InstructionKind::Terminal;
    } else if ((low & 0xfe00) == 0xb400) {
      // PUSH: reads the listed registers, LR when bit 8 is set, and SP.
      i.effects_known = true;
      i.reads = (low & 0xff) | ((low & 0x100) ? uint64_t{1} << 14 : 0) | (uint64_t{1} << 13);
      i.writes = uint64_t{1} << 13;
    } else if ((low & 0xfe00) == 0xbc00) {
      // POP: reads and increments SP and writes the listed registers (PC when bit 8 is set).
      if (low & 0x100)
        i.kind = InstructionKind::Terminal;
      i.effects_known = true;
      i.reads = uint64_t{1} << 13;
      i.writes = (uint64_t{1} << 13) | (low & 0xff) | ((low & 0x100) ? uint64_t{1} << 15 : 0);
    } else if ((low & 0xffc0) == 0x4600) {
      // MOV (register) T1, including the high-register form.
      const unsigned rd = (low & 7) | ((low & 0x80) >> 4);
      const unsigned rm = (low >> 3) & 15;
      i.effects_known = true;
      i.reads = uint64_t{1} << rm;
      i.writes = uint64_t{1} << rd;
    } else if ((low & 0xff00) == 0x4400) {
      // ADD (register) T2, including the high-register form.
      const unsigned rd = (low & 7) | ((low & 0x80) >> 4);
      const unsigned rm = (low >> 3) & 15;
      i.effects_known = true;
      i.reads = (uint64_t{1} << rd) | (uint64_t{1} << rm);
      i.writes = uint64_t{1} << rd;
    } else if ((low & 0xf800) == 0x3000) {
      // ADDS/SUBS (immediate) T1: read-modify-write of the low register.
      const uint64_t rd = uint64_t{1} << ((low >> 8) & 7);
      i.effects_known = true;
      i.reads = rd;
      i.writes = rd;
    } else if ((low & 0xf800) == 0x2000) {
      // MOVS (immediate) T1.
      i.effects_known = true;
      i.writes = uint64_t{1} << ((low >> 8) & 7);
    } else if ((low & 0xf800) == 0x2800) {
      // CMP (immediate) T1.
      i.effects_known = true;
      i.reads = uint64_t{1} << ((low >> 8) & 7);
    } else if ((low & 0xf800) == 0x6800 || (low & 0xf800) == 0x6000 || (low & 0xf800) == 0x7800 ||
               (low & 0xf800) == 0x7000 || (low & 0xf800) == 0x8800 || (low & 0xf800) == 0x8000) {
      // LDR/STR (immediate) T1 for word, byte and halfword, load or store.
      const bool load = low & 0x0800;
      const uint64_t rt = uint64_t{1} << (low & 7);
      i.effects_known = true;
      i.reads = (uint64_t{1} << ((low >> 3) & 7)) | (load ? 0 : rt);
      if (load)
        i.writes = rt;
    } else if ((low & 0xf000) == 0x9000) {
      // STR/LDR (SP-relative) T1.
      const bool load = low & 0x0800;
      const uint64_t rt = uint64_t{1} << ((low >> 8) & 7);
      i.effects_known = true;
      i.reads = (uint64_t{1} << 13) | (load ? 0 : rt);
      if (load)
        i.writes = rt;
    } else if ((low & 0xf800) == 0xa800) {
      // ADD (SP plus immediate) T1: Rd = SP + imm.
      i.effects_known = true;
      i.reads = uint64_t{1} << 13;
      i.writes = uint64_t{1} << ((low >> 8) & 7);
    } else if ((low & 0xff00) == 0xb000) {
      // ADD/SUB (SP) T2.
      i.effects_known = true;
      i.reads = uint64_t{1} << 13;
      i.writes = uint64_t{1} << 13;
    }
  } else {
    // Thumb-2: only the PC-relative forms and their register effects are decoded;
    // everything else stays Copy so the relocator's own dispatch is unchanged.
    const uint16_t hw1 = low, hw2 = high;
    if ((hw1 & 0xf800) == 0xf000 && (hw2 & 0x8000)) {
      const int64_t s = (hw1 >> 10) & 1, j1 = (hw2 >> 13) & 1, j2 = (hw2 >> 11) & 1;
      const int64_t i1 = !(j1 ^ s), i2 = !(j2 ^ s);
      if ((hw2 & 0xd000) == 0x9000) {
        const int64_t imm = (s << 24) | (i1 << 23) | (i2 << 22) | ((hw1 & 0x3ff) << 12) | ((hw2 & 0x7ff) << 1);
        i.kind = InstructionKind::Branch;
        i.target = pc + 4 + Signed(imm, 25);
        i.effects_known = true;
      } else if ((hw2 & 0xd000) == 0xd000) {
        const int64_t imm = (s << 24) | (i1 << 23) | (i2 << 22) | ((hw1 & 0x3ff) << 12) | ((hw2 & 0x7ff) << 1);
        i.kind = InstructionKind::Call;
        i.target = pc + 4 + Signed(imm, 25);
        i.effects_known = true;
        i.writes = uint64_t{1} << 14;
      } else if ((hw2 & 0xd000) == 0x8000 && ((hw1 >> 6) & 0xf) < 14) {
        // A cond of 111x means this is another 32-bit encoding (e.g. MSR), not a branch.
        const int64_t imm = (s << 20) | (j2 << 19) | (j1 << 18) | ((hw1 & 0x3f) << 12) | ((hw2 & 0x7ff) << 1);
        i.kind = InstructionKind::Conditional;
        i.target = pc + 4 + Signed(imm, 21);
        i.effects_known = true;
      }
    } else if ((hw1 & 0xff7f) == 0xf85f || (hw1 & 0xff7f) == 0xf81f || (hw1 & 0xff7f) == 0xf83f) {
      // LDR/LDRB/LDRH (literal) T2.
      const unsigned op = (hw1 >> 12) & 7;
      i.kind = InstructionKind::Literal;
      i.literal_size = op == 1 ? 1 : op == 3 ? 2 : 4;
      i.target = ((pc + 4) & ~uintptr_t{3}) + (hw2 & 0xfff);
      i.effects_known = true;
      i.writes = uint64_t{1} << ((hw2 >> 12) & 15);
    } else if ((hw1 & 0xfb00) == 0xf200 && (hw1 & 0xf) == 15 &&
               (((hw1 >> 4) & 0xf) == 0x0 || ((hw1 >> 4) & 0xf) == 0xa)) {
      // ADR.W, the ADDW/SUBW (PC) alias. Bits 7-4 are 0000 for ADDW and 1010 for
      // SUBW, which separates it from MOVW/MOVT.
      const bool subtract = ((hw1 >> 4) & 0xf) == 0xa;
      const int64_t imm = (((hw1 >> 10) & 1) << 11) | (((hw2 >> 12) & 7) << 8) | (hw2 & 0xff);
      i.kind = InstructionKind::Address;
      i.target = subtract ? (pc & ~uintptr_t{3}) - imm : (pc & ~uintptr_t{3}) + imm;
      i.effects_known = true;
      i.writes = uint64_t{1} << ((hw2 >> 8) & 15);
    }
  }
  return i;
}
} // namespace dobby
