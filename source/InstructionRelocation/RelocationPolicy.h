#pragma once
#include "InstructionRelocation/InstructionPlan.h"

#include <cstddef>
#include <cstdint>

// Planner-level invariants for instruction relocation:
//   1. The patch span ends on an instruction boundary.
//   2. An IT block is relocated whole or not at all.
//   3. A trampoline entry is a BTI landing pad whenever the target is BTI-protected.
//   4. A PAC authentication is only planned after a matching sign on the same path.
//   5. No scratch register is read while the generator is allowed to clobber it.
//   7. Unknown encodings are rejected when the policy demands proof.
// Invariant 6 (page alignment) belongs to the memory layer, not the planner.
namespace dobby {

// The ARM64 trampoline contract: X16 and X17 are scratch registers.
constexpr uint32_t kArm64ScratchMask = (uint32_t{1} << 16) | (uint32_t{1} << 17);

struct RelocationPolicy {
  // Bytes the hook patch must overwrite. The plan rounds up to a whole instruction.
  size_t required_bytes = 0;
  // Upper bound for the span; zero means unlimited.
  size_t max_span_bytes = 0;
  // Registers the trampoline generator may clobber; zero disables the liveness check.
  uint32_t scratch_mask = 0;
  // The trampoline entry must carry a BTI landing pad when the source does not.
  bool require_bti_landing_pad = false;
  // Reject an authentication that has no preceding sign inside the span.
  bool require_pac_balance = false;
  // Reject instructions whose register effects the decoder cannot prove.
  bool require_known_effects = false;
  // Treat an unconditional B (but not BL) as a function boundary inside the span.
  bool unconditional_branch_is_boundary = false;
};

enum class PlanStatus {
  Ok,
  TooShort,
  PatchLimit,
  CrossesBoundary,
  UnsupportedInstruction,
  ScratchClobbered,
  PacUnbalanced,
};

struct RelocationPlan {
  PlanStatus status = PlanStatus::Ok;
  size_t span_bytes = 0;
  size_t instruction_count = 0;
  size_t it_blocks = 0;
  size_t branches = 0;
  uint32_t scratch_reads = 0;
  int pac_depth = 0;
  bool source_has_bti = false;
  bool needs_bti_landing_pad = false;
  bool ends_on_boundary = false;
};

inline const char *PlanStatusName(PlanStatus status) {
  switch (status) {
  case PlanStatus::Ok:
    return "ok";
  case PlanStatus::TooShort:
    return "not enough readable bytes for a whole instruction";
  case PlanStatus::PatchLimit:
    return "span exceeds the policy limit";
  case PlanStatus::CrossesBoundary:
    return "span would cross a function boundary";
  case PlanStatus::UnsupportedInstruction:
    return "instruction is unsupported for relocation";
  case PlanStatus::ScratchClobbered:
    return "relocated instruction reads a clobbered scratch register";
  case PlanStatus::PacUnbalanced:
    return "pointer authentication is unbalanced";
  }
  return "unknown";
}

namespace policy_detail {
inline bool Arm64Bti(uint32_t word) {
  return (word & 0xfffffc1fU) == 0xd503241fU;
}
inline bool Arm64PacSign(uint32_t word) {
  return word == 0xd503233fU || word == 0xd503237fU || word == 0xd503211fU || word == 0xd503215fU;
}
inline bool Arm64PacAuth(uint32_t word) {
  return word == 0xd50323bfU || word == 0xd50323ffU || word == 0xd503219fU || word == 0xd50321dfU;
}
inline bool IsControlFlow(InstructionKind kind) {
  return kind == InstructionKind::Branch || kind == InstructionKind::Call || kind == InstructionKind::Conditional;
}
} // namespace policy_detail

// Common fixed-width walk shared by A64 and A32. `pointer_authentication` enables
// the BTI/PAC checks that only ARM64 has.
template <typename Decode>
inline RelocationPlan PlanFixedWidth(const void *code, size_t available, const RelocationPolicy &policy, Decode decode,
                                     bool pointer_authentication) {
  RelocationPlan plan;
  const auto *bytes = static_cast<const uint8_t *>(code);
  const uintptr_t base = reinterpret_cast<uintptr_t>(code);
  size_t consumed = 0;
  while (consumed < policy.required_bytes) {
    if (available - consumed < 4) {
      plan.status = PlanStatus::TooShort;
      break;
    }
    uint32_t word = 0;
    memcpy(&word, bytes + consumed, sizeof(word));
    if (consumed == 0 && pointer_authentication)
      plan.source_has_bti = policy_detail::Arm64Bti(word);
    const Instruction instruction = decode(word, base + consumed);
    if (instruction.kind == InstructionKind::Unsupported ||
        (policy.require_known_effects && instruction.kind == InstructionKind::Copy && !instruction.effects_known)) {
      plan.status = PlanStatus::UnsupportedInstruction;
      break;
    }
    if (instruction.effects_known && (instruction.reads & policy.scratch_mask)) {
      plan.scratch_reads |= static_cast<uint32_t>(instruction.reads & policy.scratch_mask);
      plan.status = PlanStatus::ScratchClobbered;
      break;
    }
    if (pointer_authentication) {
      if (policy_detail::Arm64PacSign(word)) {
        ++plan.pac_depth;
      } else if (policy_detail::Arm64PacAuth(word)) {
        if (policy.require_pac_balance && plan.pac_depth == 0) {
          plan.status = PlanStatus::PacUnbalanced;
          break;
        }
        if (plan.pac_depth > 0)
          --plan.pac_depth;
      }
    }
    consumed += 4;
    ++plan.instruction_count;
    if (policy_detail::IsControlFlow(instruction.kind))
      ++plan.branches;
    const bool boundary = instruction.kind == InstructionKind::Terminal ||
                          (policy.unconditional_branch_is_boundary && instruction.kind == InstructionKind::Branch);
    if (boundary && consumed < policy.required_bytes) {
      plan.status = PlanStatus::CrossesBoundary;
      break;
    }
    if (policy.max_span_bytes && consumed > policy.max_span_bytes) {
      plan.status = PlanStatus::PatchLimit;
      break;
    }
  }
  plan.span_bytes = consumed;
  if (plan.status == PlanStatus::Ok) {
    plan.ends_on_boundary = true;
    plan.needs_bti_landing_pad = pointer_authentication && policy.require_bti_landing_pad && !plan.source_has_bti;
  }
  return plan;
}

// A64 planner. Fixed-width instructions make boundary alignment trivial; the
// interesting checks are terminals, scratch liveness, BTI and PAC.
inline RelocationPlan PlanArm64(const void *code, size_t available, const RelocationPolicy &policy) {
  return PlanFixedWidth(code, available, policy, DecodeArm64, true);
}

// A32 planner: fixed 4-byte instructions, no IT blocks or pointer authentication.
inline RelocationPlan PlanArm(const void *code, size_t available, const RelocationPolicy &policy) {
  return PlanFixedWidth(code, available, policy, DecodeArm, false);
}
// T32 planner. Thumb instructions are 2- or 4-byte and IT blocks are indivisible,
// so the span may extend past required_bytes to close an IT block.
inline RelocationPlan PlanThumb(const void *code, size_t available, const RelocationPolicy &policy) {
  RelocationPlan plan;
  const auto *bytes = static_cast<const uint8_t *>(code);
  const uintptr_t base = reinterpret_cast<uintptr_t>(code);
  size_t consumed = 0;
  while (consumed < policy.required_bytes) {
    if (available - consumed < 2) {
      plan.status = PlanStatus::TooShort;
      break;
    }
    uint16_t half = 0;
    memcpy(&half, bytes + consumed, sizeof(half));
    if ((half & 0xff00) == 0xbf00 && (half & 15)) {
      const size_t block = ThumbItSize(bytes + consumed, available - consumed);
      if (!block) {
        plan.status = PlanStatus::UnsupportedInstruction;
        break;
      }
      consumed += block;
      ++plan.it_blocks;
      plan.instruction_count += block / 2;
      if (policy.max_span_bytes && consumed > policy.max_span_bytes) {
        plan.status = PlanStatus::PatchLimit;
        break;
      }
      continue;
    }
    const size_t size = ThumbWide(half) ? 4 : 2;
    if (available - consumed < size) {
      plan.status = PlanStatus::TooShort;
      break;
    }
    uint32_t word = half;
    if (size == 4) {
      uint16_t high = 0;
      memcpy(&high, bytes + consumed + 2, sizeof(high));
      word |= static_cast<uint32_t>(high) << 16;
    }
    const Instruction instruction = DecodeThumb(word, base + consumed);
    if (instruction.kind == InstructionKind::Unsupported ||
        (policy.require_known_effects && instruction.kind == InstructionKind::Copy && !instruction.effects_known)) {
      plan.status = PlanStatus::UnsupportedInstruction;
      break;
    }
    consumed += size;
    ++plan.instruction_count;
    if (policy_detail::IsControlFlow(instruction.kind))
      ++plan.branches;
    const bool boundary = instruction.kind == InstructionKind::Terminal ||
                          (policy.unconditional_branch_is_boundary && instruction.kind == InstructionKind::Branch);
    if (boundary && consumed < policy.required_bytes) {
      plan.status = PlanStatus::CrossesBoundary;
      break;
    }
    if (policy.max_span_bytes && consumed > policy.max_span_bytes) {
      plan.status = PlanStatus::PatchLimit;
      break;
    }
  }
  plan.span_bytes = consumed;
  if (plan.status == PlanStatus::Ok)
    plan.ends_on_boundary = true;
  return plan;
}

} // namespace dobby