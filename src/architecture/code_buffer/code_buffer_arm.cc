#include "support/platform_macro.h"
#if defined(TARGET_ARCH_ARM)

#include "architecture/code_buffer/code_buffer_arm.h"

arm_inst_t CodeBuffer::LoadARMInst(int offset) {
  return LoadUnaligned<arm_inst_t>(offset);
}

thumb1_inst_t CodeBuffer::LoadThumb1Inst(int offset) {
  return LoadUnaligned<thumb1_inst_t>(offset);
};

thumb2_inst_t CodeBuffer::LoadThumb2Inst(int offset) {
  return LoadUnaligned<thumb2_inst_t>(offset);
};

void CodeBuffer::RewriteAddr(int offset, addr32_t addr) {
  StoreUnaligned(offset, addr);
}

void CodeBuffer::RewriteARMInst(int offset, arm_inst_t instr) {
  StoreUnaligned(offset, instr);
}

void CodeBuffer::RewriteThumb1Inst(int offset, thumb1_inst_t instr) {
  StoreUnaligned(offset, instr);
}

void CodeBuffer::RewriteThumb2Inst(int offset, thumb2_inst_t instr) {
  StoreUnaligned(offset, instr);
}

void CodeBuffer::EmitARMInst(arm_inst_t instr) {
  dobby::store_unaligned(Reserve(sizeof(instr)), instr);
}

void CodeBuffer::EmitThumb1Inst(thumb1_inst_t instr) {
  dobby::store_unaligned(Reserve(sizeof(instr)), instr);
}

void CodeBuffer::EmitThumb2Inst(thumb2_inst_t instr) {
  dobby::store_unaligned(Reserve(sizeof(instr)), instr);
}

void CodeBuffer::Emit32(int32_t data) {
  dobby::store_unaligned(Reserve(sizeof(data)), data);
}

#endif