#include "InstructionRelocation/RelocationPolicy.h"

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

constexpr uint32_t kStpFpLr = 0xa9bf7bfd; // stp x29, x30, [sp, #-16]!
constexpr uint32_t kMovFpSp = 0x910003fd; // mov x29, sp
constexpr uint32_t kSubSp = 0xd10083ff;   // sub sp, sp, #32
constexpr uint32_t kRet = 0xd65f03c0;
constexpr uint32_t kLdr = 0xf9400020;        // ldr x0, [x1]
constexpr uint32_t kMovReg = 0xaa0103e0;     // mov x0, x1
constexpr uint32_t kStpScratch = 0xa9bf47f0; // stp x16, x17, [sp, #-16]!
constexpr uint32_t kPaciasp = 0xd503233f;
constexpr uint32_t kAutiasp = 0xd50323bf;
constexpr uint32_t kBtiC = 0xd503245f;
constexpr uint32_t kNop = 0xd503201f;
constexpr uint32_t kPrfmLiteral = 0xdc000000; // unsupported literal form

RelocationPolicy Arm64Policy(size_t required) {
  RelocationPolicy policy;
  policy.required_bytes = required;
  policy.scratch_mask = kArm64ScratchMask;
  policy.require_known_effects = true;
  return policy;
}

void TestArm64SpanAlignsToInstructions() {
  const uint32_t code[] = {kStpFpLr, kMovFpSp, kSubSp};
  auto plan = PlanArm64(code, sizeof(code), Arm64Policy(5));
  CHECK(plan.status == PlanStatus::Ok);
  CHECK(plan.span_bytes == 8);
  CHECK(plan.instruction_count == 2);
  CHECK(plan.ends_on_boundary);
  CHECK(plan.branches == 0);
}

void TestArm64CountsBranches() {
  const uint32_t code[] = {kStpFpLr, 0x94000000, 0x54000000}; // bl, b.eq
  auto plan = PlanArm64(code, sizeof(code), Arm64Policy(12));
  CHECK(plan.status == PlanStatus::Ok);
  CHECK(plan.instruction_count == 3);
  CHECK(plan.branches == 2);
}

void TestArm64TooShort() {
  const uint32_t code[] = {kStpFpLr};
  auto plan = PlanArm64(code, sizeof(code), Arm64Policy(8));
  CHECK(plan.status == PlanStatus::TooShort);
  CHECK(plan.span_bytes == 4);
  CHECK(!plan.ends_on_boundary);
}

void TestArm64CrossesBoundary() {
  const uint32_t code[] = {kRet, kNop};
  auto plan = PlanArm64(code, sizeof(code), Arm64Policy(8));
  CHECK(plan.status == PlanStatus::CrossesBoundary);
  CHECK(plan.span_bytes == 4);
}

void TestArm64RetAtBoundaryIsFine() {
  const uint32_t code[] = {kStpFpLr, kRet};
  auto plan = PlanArm64(code, sizeof(code), Arm64Policy(8));
  CHECK(plan.status == PlanStatus::Ok);
  CHECK(plan.span_bytes == 8);
}

void TestArm64Unsupported() {
  const uint32_t code[] = {kPrfmLiteral};
  auto plan = PlanArm64(code, sizeof(code), Arm64Policy(4));
  CHECK(plan.status == PlanStatus::UnsupportedInstruction);
}

void TestArm64DenyByDefault() {
  // A load/store pair without the policy's proof requirement is accepted as Copy...
  const uint32_t code[] = {kStpFpLr};
  RelocationPolicy lenient;
  lenient.required_bytes = 4;
  CHECK(PlanArm64(code, sizeof(code), lenient).status == PlanStatus::Ok);
  // ... while an instruction the decoder cannot classify fails strict mode.
  const uint32_t unknown[] = {0x4e21bc00}; // unclassified SIMD word
  CHECK(PlanArm64(unknown, sizeof(unknown), Arm64Policy(4)).status == PlanStatus::UnsupportedInstruction);
}

void TestArm64MetadataIsProven() {
  const uint32_t known[] = {kLdr, kMovReg, kStpFpLr};
  for (uint32_t word : known) {
    const Instruction instruction = DecodeArm64(word, 0x1000);
    CHECK(instruction.effects_known);
  }
}

void TestArm64ScratchLiveness() {
  const uint32_t code[] = {kStpScratch};
  auto plan = PlanArm64(code, sizeof(code), Arm64Policy(4));
  CHECK(plan.status == PlanStatus::ScratchClobbered);
  CHECK(plan.scratch_reads == kArm64ScratchMask);

  RelocationPolicy no_scratch = Arm64Policy(4);
  no_scratch.scratch_mask = 0;
  CHECK(PlanArm64(code, sizeof(code), no_scratch).status == PlanStatus::Ok);
}

void TestArm64PacBalance() {
  const uint32_t balanced[] = {kPaciasp, kAutiasp};
  auto policy = Arm64Policy(8);
  policy.require_pac_balance = true;
  auto plan = PlanArm64(balanced, sizeof(balanced), policy);
  CHECK(plan.status == PlanStatus::Ok);
  CHECK(plan.pac_depth == 0);

  const uint32_t orphan[] = {kAutiasp};
  CHECK(PlanArm64(orphan, sizeof(orphan), policy).status == PlanStatus::PacUnbalanced);

  // A prologue sign without an in-span authentication is legitimate.
  const uint32_t sign_only[] = {kPaciasp, kStpFpLr};
  plan = PlanArm64(sign_only, sizeof(sign_only), policy);
  CHECK(plan.status == PlanStatus::Ok);
  CHECK(plan.pac_depth == 1);
}

void TestArm64BtiLandingPad() {
  auto policy = Arm64Policy(4);
  policy.require_bti_landing_pad = true;
  const uint32_t protected_entry[] = {kBtiC};
  auto plan = PlanArm64(protected_entry, sizeof(protected_entry), policy);
  CHECK(plan.source_has_bti);
  CHECK(!plan.needs_bti_landing_pad);

  const uint32_t plain[] = {kNop};
  plan = PlanArm64(plain, sizeof(plain), policy);
  CHECK(!plan.source_has_bti);
  CHECK(plan.needs_bti_landing_pad);
}

void TestArm64PatchLimit() {
  const uint32_t code[] = {kStpFpLr, kMovFpSp};
  auto policy = Arm64Policy(8);
  policy.max_span_bytes = 4;
  CHECK(PlanArm64(code, sizeof(code), policy).status == PlanStatus::PatchLimit);
}

void TestThumbItBlockIsIndivisible() {
  // it eq; movs r0, #1
  const uint8_t code[] = {0x08, 0xbf, 0x01, 0x20};
  RelocationPolicy policy;
  policy.required_bytes = 2;
  auto plan = PlanThumb(code, sizeof(code), policy);
  CHECK(plan.status == PlanStatus::Ok);
  CHECK(plan.span_bytes == 4);
  CHECK(plan.it_blocks == 1);
  CHECK(plan.instruction_count == 2);
}

void TestThumbItBlockRejectsUnsafeMembers() {
  const uint8_t branch_member[] = {0x08, 0xbf, 0x00, 0xe0}; // it eq; b
  RelocationPolicy policy;
  policy.required_bytes = 4;
  CHECK(PlanThumb(branch_member, sizeof(branch_member), policy).status == PlanStatus::UnsupportedInstruction);

  const uint8_t truncated[] = {0x08, 0xbf};
  CHECK(PlanThumb(truncated, sizeof(truncated), policy).status == PlanStatus::UnsupportedInstruction);
}

void TestThumbWideInstruction() {
  const uint8_t code[] = {0x00, 0xf0, 0x4f, 0xb8}; // b.w
  RelocationPolicy policy;
  policy.required_bytes = 4;
  auto plan = PlanThumb(code, sizeof(code), policy);
  CHECK(plan.status == PlanStatus::Ok);
  CHECK(plan.span_bytes == 4);
  CHECK(plan.instruction_count == 1);
}

void TestThumbTerminalBoundary() {
  const uint8_t code[] = {0x70, 0x47, 0x01, 0x20}; // bx lr; movs r0, #1
  RelocationPolicy policy;
  policy.required_bytes = 4;
  auto plan = PlanThumb(code, sizeof(code), policy);
  CHECK(plan.status == PlanStatus::CrossesBoundary);
  CHECK(plan.span_bytes == 2);
}

void TestThumbTooShortAndPatchLimit() {
  const uint8_t code[] = {0x01, 0x20, 0x02, 0x21}; // movs r0, #1; movs r1, #2
  RelocationPolicy policy;
  policy.required_bytes = 4;
  policy.max_span_bytes = 3;
  CHECK(PlanThumb(code, 2, policy).status == PlanStatus::TooShort);
  CHECK(PlanThumb(code, sizeof(code), policy).status == PlanStatus::PatchLimit);
}

void TestThumbBranchCounted() {
  const uint8_t code[] = {0x00, 0xe0, 0x00, 0xd0}; // b.n; beq
  RelocationPolicy policy;
  policy.required_bytes = 4;
  auto plan = PlanThumb(code, sizeof(code), policy);
  CHECK(plan.status == PlanStatus::Ok);
  CHECK(plan.branches == 2);
}

void TestArmSpanAndBoundary() {
  const uint32_t code[] = {0xe92d4010, 0xea000000}; // push {r4, lr}; b
  RelocationPolicy policy;
  policy.required_bytes = 8;
  auto plan = PlanArm(code, sizeof(code), policy);
  CHECK(plan.status == PlanStatus::Ok);
  CHECK(plan.span_bytes == 8);
  CHECK(plan.instruction_count == 2);
  CHECK(plan.branches == 1);

  const uint32_t terminal[] = {0xe12fff1e, 0xe92d4010}; // bx lr; push
  plan = PlanArm(terminal, sizeof(terminal), policy);
  CHECK(plan.status == PlanStatus::CrossesBoundary);
  CHECK(plan.span_bytes == 4);
}

void TestArmTooShortUnsupportedAndLimit() {
  const uint32_t code[] = {0xe92d4010, 0xe92d4010};
  RelocationPolicy policy;
  policy.required_bytes = 8;
  CHECK(PlanArm(code, 2, policy).status == PlanStatus::TooShort);
  policy.max_span_bytes = 4;
  CHECK(PlanArm(code, sizeof(code), policy).status == PlanStatus::PatchLimit);

  const uint32_t blx[] = {0xfa000000}; // BLX (immediate) is not supported
  RelocationPolicy full;
  full.required_bytes = 4;
  CHECK(PlanArm(blx, sizeof(blx), full).status == PlanStatus::UnsupportedInstruction);
}

void TestArmLiteral() {
  const uint32_t code[] = {0xe59f0004}; // ldr r0, [pc, #4]
  RelocationPolicy policy;
  policy.required_bytes = 4;
  auto plan = PlanArm(code, sizeof(code), policy);
  CHECK(plan.status == PlanStatus::Ok);
  CHECK(plan.instruction_count == 1);
}

void TestUnconditionalBranchBoundary() {
  const uint32_t code[] = {0x14000000, 0xd503201f}; // b; nop
  RelocationPolicy policy;
  policy.required_bytes = 8;
  CHECK(PlanArm64(code, sizeof(code), policy).status == PlanStatus::Ok);
  policy.unconditional_branch_is_boundary = true;
  CHECK(PlanArm64(code, sizeof(code), policy).status == PlanStatus::CrossesBoundary);
  // A call is control flow but never a function boundary in this sense.
  const uint32_t call[] = {0x94000000, 0xd503201f}; // bl; nop
  CHECK(PlanArm64(call, sizeof(call), policy).status == PlanStatus::Ok);
}
} // namespace

int main() {
  TestArm64SpanAlignsToInstructions();
  TestArm64CountsBranches();
  TestArm64TooShort();
  TestArm64CrossesBoundary();
  TestArm64RetAtBoundaryIsFine();
  TestArm64Unsupported();
  TestArm64DenyByDefault();
  TestArm64MetadataIsProven();
  TestArm64ScratchLiveness();
  TestArm64PacBalance();
  TestArm64BtiLandingPad();
  TestArm64PatchLimit();
  TestThumbItBlockIsIndivisible();
  TestThumbItBlockRejectsUnsafeMembers();
  TestThumbWideInstruction();
  TestThumbTerminalBoundary();
  TestThumbTooShortAndPatchLimit();
  TestThumbBranchCounted();
  TestArmSpanAndBoundary();
  TestArmTooShortUnsupportedAndLimit();
  TestArmLiteral();
  TestUnconditionalBranchBoundary();
  if (failures) {
    std::fprintf(stderr, "%d checks failed\n", failures);
    return 1;
  }
  std::printf("relocation policy: all checks passed\n");
  return 0;
}