// Real compiler-generated BTI/PAC prologues. CMake builds this file with
// -mbranch-protection=standard on AArch64, so the ordinary functions below
// carry the same prologues as protected system code, while the naked ones
// pin the exact instruction sequences.
#include "dobby.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>
#if defined(__aarch64__)
#include <asm/hwcap.h>
#include <sys/auxv.h>
#endif

namespace {
int failures = 0;
#define CHECK(expr)                                                                                                    \
  do {                                                                                                                 \
    if (!(expr)) {                                                                                                     \
      std::fprintf(stderr, "FAIL %d: %s (error=%s, errno=%d)\n", __LINE__, #expr,                                      \
                   DobbyGetErrorMessage(DobbyGetLastError()), DobbyGetLastSystemError());                              \
      ++failures;                                                                                                      \
    }                                                                                                                  \
  } while (false)

using Function = int (*)(int);

// BTI c/j/jc and the implicit PAC landing pads (PACIASP/PACIBSP).
bool IsLandingPad(uint32_t word) {
  return word == 0xd503245f || word == 0xd503249f || word == 0xd50324df || word == 0xd503233f || word == 0xd503237f;
}

uint32_t FirstWord(const void *address) {
  uint32_t word = 0;
  std::memcpy(&word, address, sizeof(word));
  return word;
}

__attribute__((noinline)) int Leaf(int x) {
  return x * 3 + 1;
}

__attribute__((noinline)) int NonLeaf(int x) {
  return Leaf(x) + 2;
}

__attribute__((noinline)) int Replacement(int x) {
  return x + 100;
}

// An explicit landing pad followed by PAC signing, which the compiler usually
// folds into a single PACIASP.
extern "C" __attribute__((naked, noinline)) int ExplicitBtiPac(int) {
  asm volatile("bti c\n"
               "paciasp\n"
               "add w0, w0, #5\n"
               "autiasp\n"
               "ret\n");
}

void HookCase(const char *name, Function target, int argument, int expected_original) {
  const uint32_t entry = FirstWord(reinterpret_cast<void *>(target));
  std::printf("%s entry=%08x\n", name, entry);
  // The test would be vacuous if the compiler had not emitted protection.
  CHECK(IsLandingPad(entry));

  Function original = nullptr;
  CHECK(DobbyHook(reinterpret_cast<void *>(target), reinterpret_cast<void *>(Replacement),
                  reinterpret_cast<void **>(&original)) == RS_SUCCESS);
  if (!original)
    return;
  // The public entry stays a valid indirect-branch target after patching.
  CHECK(IsLandingPad(FirstWord(reinterpret_cast<void *>(target))));
  // So does the original trampoline, which callers reach through a pointer.
  CHECK(IsLandingPad(FirstWord(reinterpret_cast<void *>(original))));
  CHECK(target(argument) == Replacement(argument));
  CHECK(original(argument) == expected_original);
  CHECK(DobbyDestroy(reinterpret_cast<void *>(target)) == RS_SUCCESS);
  CHECK(FirstWord(reinterpret_cast<void *>(target)) == entry);
  CHECK(target(argument) == expected_original);
}

struct GuardedPage {
  size_t size = static_cast<size_t>(sysconf(_SC_PAGESIZE));
  void *memory = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  GuardedPage() {
    if (memory == MAP_FAILED)
      std::abort();
  }
  ~GuardedPage() {
    munmap(memory, size);
  }
  bool Write(const uint32_t *code, size_t length, bool guarded) {
    std::memcpy(memory, code, length);
    __builtin___clear_cache(static_cast<char *>(memory), static_cast<char *>(memory) + length);
    int protection = PROT_READ | PROT_EXEC;
#ifdef PROT_BTI
    if (guarded)
      protection |= PROT_BTI;
#else
    (void)guarded;
#endif
    return mprotect(memory, size, protection) == 0;
  }
};

// On real BTI hardware only a page mapped with PROT_BTI enforces landing pads,
// so this is the case that actually faults without one.
void GuardedCase(bool pac) {
#ifdef PROT_BTI
  GuardedPage page;
  const uint32_t explicit_code[] = {0xd503245f, 0x528000e0, 0xd65f03c0};
  const uint32_t implicit_code[] = {0xd503233f, 0x528000e0, 0xd50323bf, 0xd65f03c0};
  const uint32_t *code = pac ? implicit_code : explicit_code;
  const size_t length = pac ? sizeof(implicit_code) : sizeof(explicit_code);
  CHECK(page.Write(code, length, true));
  auto target = reinterpret_cast<Function>(page.memory);
  CHECK(target(0) == 7);
  Function original = nullptr;
  CHECK(DobbyHook(page.memory, reinterpret_cast<void *>(Replacement), reinterpret_cast<void **>(&original)) ==
        RS_SUCCESS);
  if (!original)
    return;
  CHECK(IsLandingPad(FirstWord(reinterpret_cast<void *>(original))));
  CHECK(target(0) == Replacement(0));
  CHECK(original(0) == 7);
  CHECK(DobbyDestroy(page.memory) == RS_SUCCESS);
  CHECK(target(0) == 7);
  std::printf("guarded-%s page: passed\n", pac ? "pac" : "bti");
#else
  (void)pac;
  std::printf("guarded page: PROT_BTI is not available, skipped\n");
#endif
}
} // namespace

int main(int argc, char **argv) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  DobbyRuntimeInfo info{};
  info.struct_size = sizeof(info);
  info.api_version = DOBBY_API_VERSION;
  CHECK(DobbyGetRuntimeInfo(&info) == RS_SUCCESS);
  const bool bti = (info.hardware_features & DOBBY_HW_BTI) != 0;
  const bool pac = (info.hardware_features & DOBBY_HW_PAC) != 0;
  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--require-bti"))
      CHECK(bti);
    else if (!std::strcmp(argv[i], "--require-pac"))
      CHECK(pac);
    else if (!std::strcmp(argv[i], "--require-16k"))
      CHECK(info.page_size == 16384);
    else {
      std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
      return 2;
    }
  }
  std::printf("ABI=%s page_size=%zu BTI=%d PAC=%d\n", info.architecture, info.page_size, bti, pac);

  HookCase("bti-leaf", Leaf, 3, 10);
  HookCase("pac-nonleaf", NonLeaf, 3, 12);
  HookCase("bti-pac-explicit", ExplicitBtiPac, 3, 8);
  if (bti)
    GuardedCase(false);
  if (bti && pac)
    GuardedCase(true);

  std::printf("DOBBY_RESULT {\"abi\":\"%s\",\"page_size\":%zu,\"bti\":\"%s\",\"pac\":\"%s\",\"failures\":%d}\n",
              info.architecture, info.page_size, bti ? "tested" : "skipped", pac ? "tested" : "skipped", failures);
  return failures ? 1 : 0;
}