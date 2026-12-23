#include "support/platform_macro.h"
#if defined(TARGET_ARCH_ARM64)

#include "architecture/code_buffer/code_buffer_arm64.h"

arm64_inst_t CodeBuffer::LoadInst(int offset) {
  return LoadUnaligned<arm64_inst_t>(offset);
}

void CodeBuffer::FixBindLabel(int offset, arm64_inst_t instr) {
  StoreUnaligned(offset, instr);
}

void CodeBuffer::EmitInst(arm64_inst_t instr) {
  dobby::store_unaligned(Reserve(sizeof(instr)), instr);
}

void CodeBuffer::Emit64(int64_t data) {
  dobby::store_unaligned(Reserve(sizeof(data)), data);
}

#endif