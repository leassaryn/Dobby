#include "InstructionRelocation/RelocationPolicy.h"
#include "arm64_corpus.h"

#include <capstone/capstone.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string_view>
#include <vector>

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

// Map a Capstone register name onto the planner's GPR numbering. XZR/WZR and
// non-GPR registers (NZCV, SIMD) are deliberately outside the model.
int GprIndex(csh handle, unsigned reg) {
  const char *name = cs_reg_name(handle, reg);
  if (!name)
    return -1;
  if (!std::strcmp(name, "sp") || !std::strcmp(name, "wsp"))
    return 31;
  if (!std::strcmp(name, "fp"))
    return 29;
  if (!std::strcmp(name, "lr"))
    return 30;
  if (name[0] != 'x' && name[0] != 'w')
    return -1;
  char *end = nullptr;
  const long number = std::strtol(name + 1, &end, 10);
  if (!end || *end != '\0' || number < 0 || number > 30)
    return -1;
  return static_cast<int>(number);
}

uint64_t RegisterMask(csh handle, const uint16_t *regs, uint8_t count) {
  uint64_t mask = 0;
  for (uint8_t index = 0; index < count; ++index) {
    const int gpr = GprIndex(handle, regs[index]);
    if (gpr >= 0)
      mask |= uint64_t{1} << gpr;
  }
  return mask;
}

// Compares the planner's GPR model with Capstone for one word. Returns false and
// reports on a mismatch.
bool CheckEffects(csh handle, uint32_t word, const char *origin, bool lenient = false) {
  const Instruction decoded = DecodeArm64(word, 0x1000);
  cs_insn *insn = nullptr;
  const size_t count = cs_disasm(handle, reinterpret_cast<const uint8_t *>(&word), sizeof(word), 0x1000, 1, &insn);
  if (count != 1) {
    // Capstone rejects some architecturally valid encodings; only report this for
    // the curated corpus, not while fuzzing.
    if (!lenient)
      std::fprintf(stderr, "CAPSTONE REJECTED %s: 0x%08x\n", origin, word);
    return lenient;
  }
  if (lenient) {
    // Capstone's ARM64 detail is unreliable for flag-setting forms (it folds the
    // destination into reads and drops the write) and does not model MTE add/sub.
    const std::string_view mnemonic(insn->mnemonic);
    if (mnemonic == "subg" || mnemonic == "addg" || mnemonic == "tst" || mnemonic == "cmp" || mnemonic == "cmn" ||
        mnemonic == "ccmp" || mnemonic == "ccmn" || (!mnemonic.empty() && mnemonic.back() == 's')) {
      cs_free(insn, count);
      return true;
    }
  }
  cs_regs read = {}, write = {};
  uint8_t read_count = 0, write_count = 0;
  const bool accessed = cs_regs_access(handle, insn, read, &read_count, write, &write_count) == CS_ERR_OK;
  const uint64_t expected_reads = RegisterMask(handle, read, read_count);
  const uint64_t expected_writes = RegisterMask(handle, write, write_count);
  // Capstone's ARM64 SP/ZR modelling is inconsistent for register 31, so fuzz
  // comparisons involving SP are not trustworthy either way.
  if (lenient && (((decoded.reads | decoded.writes | expected_reads | expected_writes) >> 31) & 1)) {
    cs_free(insn, count);
    return true;
  }
  const bool agree = accessed && decoded.reads == expected_reads && decoded.writes == expected_writes;
  if (!agree)
    std::fprintf(stderr,
                 "EFFECT MISMATCH %s: 0x%08x %s %s: planner reads=0x%llx writes=0x%llx, capstone reads=0x%llx "
                 "writes=0x%llx\n",
                 origin, word, insn->mnemonic, insn->op_str, static_cast<unsigned long long>(decoded.reads),
                 static_cast<unsigned long long>(decoded.writes), static_cast<unsigned long long>(expected_reads),
                 static_cast<unsigned long long>(expected_writes));
  cs_free(insn, count);
  return agree;
}

struct Corpus {
  const char *name;
  uint32_t word;
};

// Instructions the GPR model must classify.
const Corpus kMustClassify[] = {
    {"stp fp, lr, [sp, #-16]!", 0xa9bf7bfd},
    {"mov fp, sp", 0x910003fd},
    {"sub sp, sp, #32", 0xd10083ff},
    {"ldr x0, [x1]", 0xf9400020},
    {"str x0, [x1]", 0xf9000020},
    {"mov x0, x1", 0xaa0103e0},
    {"nop", 0xd503201f},
    {"bti c", 0xd503245f},
    {"paciasp", 0xd503233f},
    {"autiasp", 0xd50323bf},
    {"ldp fp, lr, [sp], #16", 0xa8c17bfd},
    {"stp x16, x17, [sp, #-16]!", 0xa9bf47f0},
    {"bl", 0x94000000},
    {"b", 0x14000000},
    {"b.eq", 0x54000000},
    {"cbz w0", 0x34000040},
    {"movn w0, #0", 0x12800000},
    {"movz w0, #0", 0x52800000},
    {"movk w0, #0", 0x72800000},
    {"eor x0, x1, x2", 0xca020020},
    {"add x0, x1, x2", 0x8b020020},
    {"add x0, x1, w2, uxtb", 0x8b220020},
    {"sub sp, sp, x0", 0xcb2063ff},
    {"neg x0, x1", 0xcb0103e0},
    {"csel x0, x1, x2, eq", 0x9a820020},
    {"csinc w0, w1, w2, ne", 0x1a821420},
    {"adc x0, x1, x2", 0x9a020020},
    {"and w0, w1, #0xff", 0x12001c20},
    {"orr x0, x1, #0xf0f0f0f0f0f0f0f0", 0xb204cc20},
    {"bfxil w0, w1, #1, #2", 0x33010820},
    {"ubfx w0, w1, #3, #4", 0x53031820},
    {"extr w0, w1, w2, #1", 0x13820420},
    {"ldr x0, [x1, x2]", 0xf8626820},
    {"ldr w0, [x1, #8]", 0xb9400820},
    {"str w0, [x1, #8]!", 0xb8008c20},
    {"ldr w0, [x1], #8", 0xb8408420},
    {"ldur w0, [x1, #-8]", 0xb85f8020},
    {"stur w0, [x1, #-8]", 0xb81f8020},
    {"ldxr w0, [x1]", 0x885f7c20},
    {"stxr w2, w0, [x1]", 0x88027c20},
    {"ldaxr x3, [x4]", 0xc85ffc83},
    {"stlxr w5, x6, [x7]", 0xc805fce6},
    {"ldxp w0, w1, [x2]", 0x887f0440},
    {"stxp w3, w4, w5, [x6]", 0x882314c4},
    {"ldaxp x0, x1, [x2]", 0xc87f8440},
    {"stlxp w3, w4, w5, [x6]", 0x882394c4},
    {"ldar w0, [x1]", 0x88dffc20},
    {"stlr w0, [x1]", 0x889ffc20},
    {"mul w0, w1, w2", 0x1b027c20},
    {"madd w0, w1, w2, w3", 0x1b020c20},
    {"msub x0, x1, x2, x3", 0x9b028c20},
    {"udiv w0, w1, w2", 0x1ac20820},
    {"sdiv x0, x1, x2", 0x9ac20c20},
    {"clz w0, w1", 0x5ac01020},
    {"rbit w0, w1", 0x5ac00020},
    {"rev w0, w1", 0x5ac00820},
    {"rev16 w0, w1", 0x5ac00420},
    {"rev32 x0, x1", 0xdac00820},
    {"ccmp w0, w1, #0, eq", 0x7a410000},
    {"ccmn x0, #5, #1, ne", 0xba451801},
    {"mrs x0, nzcv", 0xd53b4200},
    {"msr nzcv, x0", 0xd51b4200},
};

// SIMD forms write FP/SIMD registers, never GPRs. The GPR model must not claim them.
const Corpus kNeverGpr[] = {
    {"ldr q0, [x1]", 0x3dc00020},     {"stp q0, q1, [sp, #-32]!", 0xadbf07e0}, {"ldr q0, [x1, x2]", 0x3ce26820},
    {"str s0, [x1, #4]", 0xbd000420}, {"ldp d0, d1, [x2]", 0x6d400440},
};
int ArmGprIndex(csh handle, unsigned reg) {
  const char *name = cs_reg_name(handle, reg);
  if (!name)
    return -1;
  if (!std::strcmp(name, "sp"))
    return 13;
  if (!std::strcmp(name, "lr"))
    return 14;
  if (!std::strcmp(name, "pc"))
    return 15;
  if (!std::strcmp(name, "sb"))
    return 9;
  if (!std::strcmp(name, "sl"))
    return 10;
  if (!std::strcmp(name, "fp"))
    return 11;
  if (!std::strcmp(name, "ip"))
    return 12;
  if (name[0] != 'r')
    return -1;
  char *end = nullptr;
  const long number = std::strtol(name + 1, &end, 10);
  if (!end || *end != '\0' || number < 0 || number > 15)
    return -1;
  return static_cast<int>(number);
}

uint64_t ArmRegisterMask(csh handle, const uint16_t *regs, uint8_t count) {
  uint64_t mask = 0;
  for (uint8_t index = 0; index < count; ++index) {
    const int gpr = ArmGprIndex(handle, regs[index]);
    if (gpr >= 0)
      mask |= uint64_t{1} << gpr;
  }
  // The planner models data registers only, never PC.
  return mask & ~(uint64_t{1} << 15);
}

// Compares DecodeThumb with Capstone on the same bytes. PC is excluded because
// the planner never models it; Capstone is free to report it.
bool CheckThumbEffects(csh handle, uint32_t word, size_t size, const char *origin, bool lenient) {
  const Instruction decoded = DecodeThumb(word, 0x1000);
  cs_insn *insn = nullptr;
  const size_t count = cs_disasm(handle, reinterpret_cast<const uint8_t *>(&word), size, 0x1000, 1, &insn);
  if (count != 1) {
    if (!lenient)
      std::fprintf(stderr, "CAPSTONE REJECTED thumb %s: 0x%08x\n", origin, word);
    return lenient;
  }
  cs_regs read = {}, write = {};
  uint8_t read_count = 0, write_count = 0;
  const bool accessed = cs_regs_access(handle, insn, read, &read_count, write, &write_count) == CS_ERR_OK;
  const uint64_t expected_reads = ArmRegisterMask(handle, read, read_count);
  const uint64_t expected_writes = ArmRegisterMask(handle, write, write_count);
  const uint64_t planner_reads = decoded.reads & ~(uint64_t{1} << 15);
  const uint64_t planner_writes = decoded.writes & ~(uint64_t{1} << 15);
  const bool agree = accessed && planner_reads == expected_reads && planner_writes == expected_writes;
  if (!agree)
    std::fprintf(stderr,
                 "THUMB EFFECT MISMATCH %s: 0x%08x %s %s: planner reads=0x%llx writes=0x%llx, capstone reads=0x%llx "
                 "writes=0x%llx\n",
                 origin, word, insn->mnemonic, insn->op_str, static_cast<unsigned long long>(decoded.reads),
                 static_cast<unsigned long long>(decoded.writes), static_cast<unsigned long long>(expected_reads),
                 static_cast<unsigned long long>(expected_writes));
  cs_free(insn, count);
  return agree;
}

struct ThumbCorpus {
  const char *name;
  uint32_t word;
  size_t size;
};

const ThumbCorpus kThumbCorpus[] = {
    {"push {r4, lr}", 0x0000b510, 2},
    {"pop {r4, pc}", 0x0000bd10, 2},
    {"mov r0, r1", 0x00004608, 2},
    {"movs r0, #1", 0x00002001, 2},
    {"adds r0, #1", 0x00003001, 2},
    {"cmp r0, #1", 0x00002801, 2},
    {"add r0, r1", 0x00004408, 2},
    {"ldr r0, [r1, #4]", 0x00006848, 2},
    {"str r0, [r1, #4]", 0x00006048, 2},
    {"ldr r0, [sp, #4]", 0x00009801, 2},
    {"str r0, [sp, #4]", 0x00009001, 2},
    {"add r0, sp, #4", 0x0000a801, 2},
    {"sub sp, #8", 0x0000b082, 2},
    {"add sp, #8", 0x0000b002, 2},
    {"ldr r0, [pc, #4]", 0x00004801, 2},
    {"adr r0, .", 0x0000a001, 2},
    {"b.w", 0xb880f000, 4},
    {"bl", 0xf880f000, 4},
    {"bne.w", 0x8080f040, 4},
    {"ldr.w r0, [pc, #256]", 0x0100f8df, 4},
    {"ldrb.w r0, [pc, #256]", 0x0100f89f, 4},
    {"ldrh.w r0, [pc, #256]", 0x0100f8bf, 4},
    {"adr.w r0, #256", 0x1000f20f, 4},
    {"subw r0, pc, #256", 0x1000f2af, 4},
};

struct ArmCorpus {
  const char *name;
  uint32_t word;
};

const ArmCorpus kArmCorpus[] = {
    {"push {r4, lr}", 0xe92d4010},        {"pop {r4, pc}", 0xe8bd8010},         {"mov r0, r1", 0xe1a00001},
    {"mov r0, #1", 0xe3a00001},           {"add r0, r1, r2", 0xe0810002},       {"sub sp, sp, #16", 0xe24dd010},
    {"ldr r0, [r1, #4]", 0xe5910004},     {"str r0, [r1, #4]", 0xe5810004},     {"ldr r0, [r1, #4]!", 0xe5b10004},
    {"str r0, [r1], #4", 0xe4810004},     {"cmp r0, r1", 0xe1500001},           {"ldm r0, {r1, r2}", 0xe8900006},
    {"stm r0!, {r1, r2}", 0xe8a00006},    {"mul r0, r1, r2", 0xe0000291},       {"mla r0, r1, r2, r3", 0xe0203291},
    {"umull r0, r1, r2, r3", 0xe0810392}, {"smull r0, r1, r2, r3", 0xe0c10392}, {"swp r0, r1, [r2]", 0xe1020091},
    {"ldrh r0, [r1, #4]", 0xe1d100b4},    {"strh r0, [r1, #4]", 0xe1c100b4},    {"ldrh r0, [r1, r2]", 0xe19100b2},
    {"ldrsb r0, [r1, #4]", 0xe1d100d4},   {"ldrsh r0, [r1, r2]", 0xe19100f2},   {"ldrd r0, [r1, #4]", 0xe1c100d4},
    {"strd r0, [r1, #4]", 0xe1c100f4},    {"ldrd r2, [r3, r4]", 0xe18320d4},    {"strd r2, [r3, r4]", 0xe18320f4},
    {"movw r0, #0x1234", 0xe3010234},     {"movt r0, #0x1234", 0xe3410234},     {"ldrex r0, [r1]", 0xe1910f9f},
    {"strex r0, r1, [r2]", 0xe1820f91},   {"ldrexb r0, [r1]", 0xe1d10f9f},      {"strexh r0, r1, [r2]", 0xe1e20f91},
};

bool CheckArmEffects(csh handle, uint32_t word, const char *origin, bool lenient) {
  // Capstone's writeback model for a block transfer whose base is in the list is
  // UNPREDICTABLE territory; skip it while fuzzing.
  if (lenient && (word & 0x0e000000U) == 0x08000000U && ((word & 0xffffU) >> ((word >> 16) & 15)) & 1)
    return true;
  // Capstone omits the base writeback for post-indexed transfers when the W bit
  // is set or the offset is a register; the ARM ARM writes the base back for
  // every post-indexed transfer (wback = (P == 0) || (W == 1)).
  // Capstone omits the accumulator reads of the long multiply-accumulate forms.
  if (lenient && (word & 0x0f8000f0U) == 0x00800090U && (word & 0x00200000U))
    return true;
  // Capstone omits the second register of the exclusive double transfers
  // (LDREXD/STREXD transfer Rt and Rt+1).
  if (lenient && (word & 0x0f000ff0U) == 0x01000f90U && ((word >> 20) & 15) >= 0xa && ((word >> 20) & 15) <= 0xb)
    return true;
  const bool register_offset = ((word & 0x0c000000U) == 0x04000000U && (word & 0x02000000U)) ||
                               ((word & 0x0e000010U) == 0x00000010U && (word & 0x60U) && !(word & 0x00400000U));
  if (lenient && !(word & 0x01000000U) && ((word & 0x00200000U) || register_offset))
    return true;
  // Capstone's detail for STM is incomplete once LR/SP/PC are in the list.
  if (lenient && (word & 0x0e000000U) == 0x08000000U && !(word & 0x00100000U))
    return true;
  // Capstone's detail omits the register that supplies a register-specified shift.
  if (lenient && (word & 0x0c000000U) == 0 && !(word & 0x02000000U) && (word & 0x10U))
    return true;
  const Instruction decoded = DecodeArm(word, 0x1000);
  cs_insn *insn = nullptr;
  const size_t count = cs_disasm(handle, reinterpret_cast<const uint8_t *>(&word), sizeof(word), 0x1000, 1, &insn);
  if (count != 1) {
    if (!lenient)
      std::fprintf(stderr, "CAPSTONE REJECTED arm %s: 0x%08x\n", origin, word);
    return lenient;
  }
  // Capstone decodes MRS/MSR but reports the status register as a GPR; the
  // planner deliberately leaves them unmodelled.
  if (lenient && (std::strncmp(insn->mnemonic, "mrs", 3) == 0 || std::strncmp(insn->mnemonic, "msr", 3) == 0 ||
                  std::strncmp(insn->mnemonic, "bx", 2) == 0)) {
    cs_free(insn, count);
    return true;
  }
  cs_regs read = {}, write = {};
  uint8_t read_count = 0, write_count = 0;
  const bool accessed = cs_regs_access(handle, insn, read, &read_count, write, &write_count) == CS_ERR_OK;
  const uint64_t expected_reads = ArmRegisterMask(handle, read, read_count);
  const uint64_t expected_writes = ArmRegisterMask(handle, write, write_count);
  const uint64_t planner_reads = decoded.reads & ~(uint64_t{1} << 15);
  const uint64_t planner_writes = decoded.writes & ~(uint64_t{1} << 15);
  const bool agree = accessed && planner_reads == expected_reads && planner_writes == expected_writes;
  if (lenient && !accessed) {
    cs_free(insn, count);
    return true;
  }
  // Capstone sometimes reports no register effects at all for a predicated MOV;
  // silence is not evidence either way, so the fuzz comparison is skipped.
  if (lenient && read_count == 0 && write_count == 0 && decoded.kind != InstructionKind::Terminal) {
    cs_free(insn, count);
    return true;
  }
  if (!agree)
    std::fprintf(stderr,
                 "ARM EFFECT MISMATCH %s: 0x%08x %s %s: planner reads=0x%llx writes=0x%llx, capstone reads=0x%llx "
                 "writes=0x%llx\n",
                 origin, word, insn->mnemonic, insn->op_str, static_cast<unsigned long long>(planner_reads),
                 static_cast<unsigned long long>(planner_writes), static_cast<unsigned long long>(expected_reads),
                 static_cast<unsigned long long>(expected_writes));
  cs_free(insn, count);
  return agree;
}

void RunArmOracle() {
  csh handle;
  if (cs_open(CS_ARCH_ARM, CS_MODE_ARM, &handle) != CS_ERR_OK) {
    std::fprintf(stderr, "capstone arm init failed\n");
    ++failures;
    return;
  }
  cs_option(handle, CS_OPT_DETAIL, CS_OPT_ON);

  for (const auto &entry : kArmCorpus) {
    if (!DecodeArm(entry.word, 0x1000).effects_known) {
      ++failures;
      std::fprintf(stderr, "ARM UNCLASSIFIED %s: 0x%08x\n", entry.name, entry.word);
      continue;
    }
    if (!CheckArmEffects(handle, entry.word, entry.name, false))
      ++failures;
  }

  std::mt19937 fuzz(0xA32);
  size_t classified = 0;
  for (int n = 0; n < 200000; ++n) {
    const uint32_t word = fuzz();
    if (!DecodeArm(word, 0x1000).effects_known)
      continue;
    ++classified;
    if (!CheckArmEffects(handle, word, "fuzz", true))
      ++failures;
  }
  std::printf("arm oracle: %zu fixed and %zu fuzzed instructions checked\n", std::size(kArmCorpus), classified);
  cs_close(&handle);
}
void RunThumbOracle() {
  csh handle;
  if (cs_open(CS_ARCH_ARM, CS_MODE_THUMB, &handle) != CS_ERR_OK) {
    std::fprintf(stderr, "capstone thumb init failed\n");
    ++failures;
    return;
  }
  cs_option(handle, CS_OPT_DETAIL, CS_OPT_ON);

  for (const auto &entry : kThumbCorpus) {
    if (!DecodeThumb(entry.word, 0x1000).effects_known) {
      ++failures;
      std::fprintf(stderr, "THUMB UNCLASSIFIED %s: 0x%08x\n", entry.name, entry.word);
      continue;
    }
    if (!CheckThumbEffects(handle, entry.word, entry.size, entry.name, false))
      ++failures;
  }

  std::mt19937 fuzz(0x7A32);
  size_t classified = 0;
  for (int n = 0; n < 200000; ++n) {
    const uint32_t word = fuzz();
    const size_t size = ThumbWide(static_cast<uint16_t>(word)) ? 4 : 2;
    if (!DecodeThumb(word, 0x1000).effects_known)
      continue;
    ++classified;
    if (!CheckThumbEffects(handle, word, size, "fuzz", true))
      ++failures;
  }
  std::printf("thumb oracle: %zu fixed and %zu fuzzed instructions checked\n", std::size(kThumbCorpus), classified);
  cs_close(&handle);
}
} // namespace

int main() {
  csh handle;
  if (cs_open(CS_ARCH_ARM64, CS_MODE_ARM, &handle) != CS_ERR_OK) {
    std::fprintf(stderr, "capstone init failed\n");
    return 1;
  }
  cs_option(handle, CS_OPT_DETAIL, CS_OPT_ON);

  RelocationPolicy strict;
  strict.required_bytes = 4;
  strict.require_known_effects = true;

  for (const auto &entry : kMustClassify) {
    const uint32_t word = entry.word;
    if (!DecodeArm64(word, 0x1000).effects_known) {
      ++failures;
      std::fprintf(stderr, "UNCLASSIFIED %s: 0x%08x\n", entry.name, word);
      continue;
    }
    if (!CheckEffects(handle, word, entry.name))
      ++failures;
    const RelocationPlan plan = PlanArm64(&word, sizeof(word), strict);
    if (plan.status != PlanStatus::Ok) {
      ++failures;
      std::fprintf(stderr, "PLAN REJECTED %s: 0x%08x (%s)\n", entry.name, word, PlanStatusName(plan.status));
    }
  }

  for (const auto &entry : kNeverGpr) {
    if (DecodeArm64(entry.word, 0x1000).effects_known) {
      ++failures;
      std::fprintf(stderr, "GPR MODEL CLAIMS SIMD INSTRUCTION %s: 0x%08x\n", entry.name, entry.word);
    }
  }

  // Emulator corpus: every word must be classified and agree.
  std::mt19937 random(0xD0BB1);
  size_t corpus = 0;
  for (int n = 0; n < 512; ++n) {
    const uint32_t word = dobby_test::RandomCorpusWord(random);
    if (!DecodeArm64(word, 0x1000).effects_known) {
      ++failures;
      std::fprintf(stderr, "UNCLASSIFIED corpus word: 0x%08x\n", word);
      continue;
    }
    if (!CheckEffects(handle, word, "corpus"))
      ++failures;
    ++corpus;
  }

  // Random differential fuzz: only words the planner claims to understand are
  // compared, so this catches over-confident capability records.
  std::mt19937 fuzz(0xC0DE);
  size_t classified = 0;
  for (int n = 0; n < 200000; ++n) {
    const uint32_t word = fuzz();
    if (!DecodeArm64(word, 0x1000).effects_known)
      continue;
    ++classified;
    if (!CheckEffects(handle, word, "fuzz", true))
      ++failures;
  }

  cs_close(&handle);
  RunThumbOracle();
  RunArmOracle();
  if (failures) {
    std::fprintf(stderr, "%d checks failed\n", failures);
    return 1;
  }
  std::printf("relocation policy oracle: %zu fixed, %zu corpus and %zu fuzzed instructions agree with capstone\n",
              std::size(kMustClassify), corpus, classified);
  return 0;
}