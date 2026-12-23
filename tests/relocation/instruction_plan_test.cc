#include "architecture/common/instruction_plan.h"

#include <cstdio>

namespace {
int failures = 0;
#define CHECK(x)                                                                                                       \
  do {                                                                                                                 \
    if (!(x)) {                                                                                                        \
      ++failures;                                                                                                      \
      std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x);                                                             \
    }                                                                                                                  \
  } while (0)

using namespace dobby;

constexpr uint64_t Reg(unsigned n) {
  return uint64_t{1} << n;
}

void TestArm64Branches() {
  const Instruction b = DecodeArm64(0x14000002, 0x1000);
  CHECK(b.kind == InstructionKind::Branch);
  CHECK(b.target == 0x1008);
  CHECK(b.effects_known);
  CHECK(b.writes == 0);

  const Instruction bl = DecodeArm64(0x97ffffff, 0x1000);
  CHECK(bl.kind == InstructionKind::Call);
  CHECK(bl.target == 0x0ffc);
  CHECK(bl.writes == Reg(30));

  const Instruction bcond = DecodeArm64(0x54000040, 0x1000);
  CHECK(bcond.kind == InstructionKind::Conditional);
  CHECK(bcond.target == 0x1008);
  CHECK(bcond.effects_known);

  const Instruction cbz = DecodeArm64(0xb4000040, 0x1000);
  CHECK(cbz.kind == InstructionKind::Conditional);
  CHECK(cbz.target == 0x1008);
  CHECK(cbz.reads == Reg(0));
}

void TestArm64LiteralAndAddress() {
  const Instruction ldr = DecodeArm64(0x58000040, 0x1000);
  CHECK(ldr.kind == InstructionKind::Literal);
  CHECK(ldr.target == 0x1008);
  CHECK(ldr.literal_size == 8);
  CHECK(ldr.writes == Reg(0));

  const Instruction adrp = DecodeArm64(0xd0000000, 0x1000);
  CHECK(adrp.kind == InstructionKind::Address);
  CHECK(adrp.target == 0x3000);
  CHECK(adrp.writes == Reg(0));

  const Instruction adr = DecodeArm64(0x10000040, 0x1000);
  CHECK(adr.kind == InstructionKind::Address);
  CHECK(adr.target == 0x1008);
}

void TestArm64Terminals() {
  const Instruction ret = DecodeArm64(0xd65f03c0, 0x1000);
  CHECK(ret.kind == InstructionKind::Terminal);
  CHECK(ret.reads == Reg(30));

  const Instruction br = DecodeArm64(0xd61f0020, 0x1000);
  CHECK(br.kind == InstructionKind::Terminal);
  CHECK(br.reads == Reg(1));

  const Instruction retaa = DecodeArm64(0xd65f0bff, 0x1000);
  CHECK(retaa.kind == InstructionKind::Terminal);
  CHECK(retaa.reads == Reg(30));
}

void TestArm64DataAndMemory() {
  const Instruction add = DecodeArm64(0x8b020020, 0x1000);
  CHECK(add.effects_known);
  CHECK(add.reads == (Reg(1) | Reg(2)));
  CHECK(add.writes == Reg(0));

  const Instruction mov32 = DecodeArm64(0x2a0103e0, 0x1000);
  CHECK(mov32.effects_known);
  CHECK(mov32.reads == Reg(1));
  CHECK(mov32.writes == Reg(0));

  const Instruction mov64 = DecodeArm64(0xaa0103e0, 0x1000);
  CHECK(mov64.effects_known);
  CHECK(mov64.reads == Reg(1));
  CHECK(mov64.writes == Reg(0));

  const Instruction stp = DecodeArm64(0xa9bf7bfd, 0x1000);
  CHECK(stp.effects_known);
  CHECK(stp.reads & Reg(29));
  CHECK(stp.reads & Reg(30));
  CHECK(stp.writes & Reg(31));
}

void TestArmBranches() {
  const Instruction b = DecodeArm(0xea000000, 0x1000);
  CHECK(b.kind == InstructionKind::Branch);
  CHECK(b.target == 0x1008);

  const Instruction bl = DecodeArm(0xeb000000, 0x1000);
  CHECK(bl.kind == InstructionKind::Call);
  CHECK(bl.target == 0x1008);
}

void TestArmLiteral() {
  const Instruction ldr = DecodeArm(0xe59f0008, 0x1000);
  CHECK(ldr.kind == InstructionKind::Literal);
  CHECK(ldr.target == 0x1010);
  CHECK(ldr.literal_size == 4);
  CHECK(ldr.writes == Reg(0));
}

void TestArmTerminal() {
  const Instruction bx = DecodeArm(0xe12fff1e, 0x1000);
  CHECK(bx.kind == InstructionKind::Terminal);
  CHECK(bx.reads == Reg(14));
}

void TestArmRegisterEffects() {
  const Instruction movw = DecodeArm(0xe3010234, 0x1000);
  CHECK(movw.effects_known);
  CHECK(movw.writes == Reg(0));
  CHECK(movw.reads == 0);

  const Instruction movt = DecodeArm(0xe3410234, 0x1000);
  CHECK(movt.effects_known);
  CHECK(movt.writes == Reg(0));
  CHECK(movt.reads == Reg(0));

  const Instruction push = DecodeArm(0xe92d4010, 0x1000);
  CHECK(push.effects_known);
  CHECK(push.reads & Reg(13));
  CHECK(push.reads & Reg(4));
  CHECK(push.reads & Reg(14));
  CHECK(push.writes == Reg(13));

  const Instruction pop = DecodeArm(0xe8bd8010, 0x1000);
  CHECK(pop.effects_known);
  CHECK(pop.reads == Reg(13));
  CHECK(pop.writes & Reg(4));
  CHECK(pop.writes & Reg(15));
}
} // namespace

int main() {
  TestArm64Branches();
  TestArm64LiteralAndAddress();
  TestArm64Terminals();
  TestArm64DataAndMemory();
  TestArmBranches();
  TestArmLiteral();
  TestArmTerminal();
  TestArmRegisterEffects();
  if (failures != 0)
    std::fprintf(stderr, "%d instruction-plan checks failed\n", failures);
  return failures == 0 ? 0 : 1;
}