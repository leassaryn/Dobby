#include "support/platform_macro.h"
#if defined(TARGET_ARCH_ARM)

#include "architecture/assembler/assembler_arm.h"
#include "architecture/codegen/codegen_arm.h"

#include "architecture/arm/arm_instruction_relocation.h"
#include "architecture/common/relocation_policy.h"

#include "memory/near_memory_arena.h"
#include "backend/routing/routing_plugin/routing_plugin.h"

using namespace zz::arm;

static CodeBufferBase *generate_arm_trampoline(addr32_t from, addr32_t to) {
  TurboAssembler turbo_assembler_((void *)from);
#define _ turbo_assembler_.

  CodeGen codegen(&turbo_assembler_);
  codegen.LiteralLdrBranch(to);

  return turbo_assembler_.GetCodeBuffer()->Copy();
}

CodeBufferBase *generate_thumb_trampoline(addr32_t from, addr32_t to) {
  ThumbTurboAssembler thumb_turbo_assembler_((void *)from);
#undef _
#define _ thumb_turbo_assembler_.

  _ AlignThumbNop();
  _ t2_ldr(pc, MemOperand(pc, 0));
  _ EmitAddress(to);

  return thumb_turbo_assembler_.GetCodeBuffer()->Copy();
}

// A four-byte patch clobbers less of the target and lets tiny thunks be hooked.
// It is only used when the decoder proves the patch spans exactly four bytes, so
// it can never split a wide Thumb instruction or cross a function boundary.
CodeBufferBase *GenerateFourByteTrampolineBuffer(InterceptRouting *routing, addr_t from, addr_t to) {
  const bool thumb = (from & 1) != 0;
  const addr_t src = thumb ? (from & ~addr_t{1}) : from;
  if (thumb) {
    // A Thumb branch stays in Thumb state, so both sides must be Thumb.
    if ((to & 1) == 0)
      return nullptr;
    dobby::RelocationPolicy policy;
    policy.required_bytes = 4;
    const dobby::RelocationPlan plan = dobby::PlanThumb(reinterpret_cast<void *>(src), 4, policy);
    if (plan.status != dobby::PlanStatus::Ok || plan.span_bytes != 4)
      return nullptr;
    constexpr int64_t kRange = int64_t{1} << 24;
    const addr_t target = to & ~addr_t{1};
    const int64_t direct = static_cast<int64_t>(target) - static_cast<int64_t>(src) - 4;
    if ((direct % 2) == 0 && direct >= -kRange && direct < kRange) {
      ThumbTurboAssembler patch(reinterpret_cast<void *>(src));
      patch.t2_b(static_cast<int32_t>(direct));
      return patch.GetCodeBuffer()->Copy();
    }
    // The replacement is out of the Thumb-2 branch range: put a relay within
    // range that performs the full jump.
    ThumbTurboAssembler relay(nullptr);
    relay.t2_ldr(pc, MemOperand(pc, 0));
    relay.EmitAddress(to);
    CodeBufferBase *relay_buffer = relay.GetCodeBuffer();
    std::unique_ptr<AssemblyCodeChunk> chunk(NearMemoryArena::AllocateCodeChunk(src, kRange, relay_buffer->getSize()));
    if (!chunk)
      return nullptr;
    const addr_t relay_address = chunk->raw_instruction_start();
    const int64_t relay_offset = static_cast<int64_t>(relay_address) - static_cast<int64_t>(src) - 4;
    if ((relay_address & 3) || (relay_offset % 2) || relay_offset < -kRange || relay_offset >= kRange ||
        CodePatch(chunk->address, static_cast<uint8_t *>(relay_buffer->getRawBuffer()),
                  static_cast<uint32_t>(relay_buffer->getSize())) != kMemoryOperationSuccess) {
      return nullptr;
    }
    routing->SetRelay(std::move(chunk));
    ThumbTurboAssembler patch(reinterpret_cast<void *>(src));
    patch.t2_b(static_cast<int32_t>(relay_offset));
    return patch.GetCodeBuffer()->Copy();
  }

  // A32: a plain B stays in ARM state, so both sides must be ARM.
  if (to & 1)
    return nullptr;
  constexpr int64_t kRange = int64_t{1} << 25;
  const int64_t direct = static_cast<int64_t>(to) - static_cast<int64_t>(src) - 8;
  if ((direct % 4) == 0 && direct >= -kRange && direct < kRange) {
    TurboAssembler patch(reinterpret_cast<void *>(src));
    patch.b(static_cast<int>(direct));
    return patch.GetCodeBuffer()->Copy();
  }
  TurboAssembler relay(nullptr);
  CodeGen codegen(&relay);
  codegen.LiteralLdrBranch(to);
  CodeBufferBase *relay_buffer = relay.GetCodeBuffer();
  std::unique_ptr<AssemblyCodeChunk> chunk(NearMemoryArena::AllocateCodeChunk(src, kRange, relay_buffer->getSize()));
  if (!chunk)
    return nullptr;
  const addr_t relay_address = chunk->raw_instruction_start();
  const int64_t relay_offset = static_cast<int64_t>(relay_address) - static_cast<int64_t>(src) - 8;
  if ((relay_address & 3) || (relay_offset % 4) || relay_offset < -kRange || relay_offset >= kRange ||
      CodePatch(chunk->address, static_cast<uint8_t *>(relay_buffer->getRawBuffer()),
                static_cast<uint32_t>(relay_buffer->getSize())) != kMemoryOperationSuccess) {
    return nullptr;
  }
  routing->SetRelay(std::move(chunk));
  TurboAssembler patch(reinterpret_cast<void *>(src));
  patch.b(static_cast<int>(relay_offset));
  return patch.GetCodeBuffer()->Copy();
}
CodeBufferBase *GenerateNormalTrampolineBuffer(addr_t from, addr_t to) {
  enum ExecuteState { ARMExecuteState, ThumbExecuteState };

  // set instruction running state
  ExecuteState execute_state_;
  execute_state_ = ARMExecuteState;
  if ((addr_t)from % 2) {
    execute_state_ = ThumbExecuteState;
  }

  if (execute_state_ == ARMExecuteState) {
    return generate_arm_trampoline(from, to);
  } else {
    // Check if needed pc align, (relative pc instructions needed 4 align)
    from = ALIGN(from, 2);
    return generate_thumb_trampoline(from, to);
  }
  return NULL;
}

CodeBufferBase *GenerateNearTrampolineBuffer(InterceptRouting *routing, addr_t src, addr_t dst) {
  return NULL;
}

#endif