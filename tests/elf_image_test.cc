#include "runtime/elf_image.h"
#include "dobby.h"

#include <array>
#include <cstdio>
#include <cstring>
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

alignas(16) std::array<uint8_t, 4096> bytes;
uintptr_t base = 0;

constexpr size_t kPhdrOffset = 0;
constexpr size_t kDynamicOffset = 0x100;
constexpr size_t kStringOffset = 0x200;
constexpr size_t kSymbolOffset = 0x280;
constexpr size_t kRelocOffset = 0x300;
constexpr size_t kSlotOffset = 0x380;
constexpr size_t kNoteOffset = 0x400;
constexpr size_t kHeaderCount = 3;
constexpr size_t kStringSize = 64;

#if __SIZEOF_POINTER__ == 8
using Relocation = ElfW(Rela);
constexpr auto kRelocationKind = DT_RELA;
constexpr auto kImportType = R_AARCH64_JUMP_SLOT;
#else
using Relocation = ElfW(Rel);
constexpr auto kRelocationKind = DT_REL;
constexpr auto kImportType = R_ARM_JUMP_SLOT;
#endif

template <typename T> T *At(size_t offset) {
  return reinterpret_cast<T *>(base + offset);
}

struct Options {
  bool terminate = true;
  bool build_id = true;
  int symbol_name = 0;
  uintptr_t slot_offset = kSlotOffset;
};

ElfImage Build(const Options &options) {
  bytes.fill(0);
  base = reinterpret_cast<uintptr_t>(bytes.data());

  auto *headers = At<ElfW(Phdr)>(kPhdrOffset);
  headers[0].p_type = PT_LOAD;
  headers[0].p_flags = PF_R | PF_W | PF_X;
  headers[0].p_offset = 0;
  headers[0].p_vaddr = 0;
  headers[0].p_filesz = bytes.size();
  headers[0].p_memsz = bytes.size();
  headers[0].p_align = 0x1000;

  headers[1].p_type = PT_DYNAMIC;
  headers[1].p_vaddr = kDynamicOffset;
  headers[1].p_memsz = (options.terminate ? 8 : 7) * sizeof(ElfW(Dyn));

  headers[2].p_type = options.build_id ? PT_NOTE : PT_NULL;
  headers[2].p_vaddr = kNoteOffset;
  headers[2].p_memsz = options.build_id ? sizeof(ElfW(Nhdr)) + 8 : 0;

  auto *dynamic = At<ElfW(Dyn)>(kDynamicOffset);
  size_t i = 0;
  dynamic[i].d_tag = DT_STRTAB;
  dynamic[i++].d_un.d_ptr = kStringOffset;
  dynamic[i].d_tag = DT_STRSZ;
  dynamic[i++].d_un.d_val = kStringSize;
  dynamic[i].d_tag = DT_SYMTAB;
  dynamic[i++].d_un.d_ptr = kSymbolOffset;
  dynamic[i].d_tag = DT_SYMENT;
  dynamic[i++].d_un.d_val = sizeof(ElfW(Sym));
  dynamic[i].d_tag = DT_JMPREL;
  dynamic[i++].d_un.d_ptr = kRelocOffset;
  dynamic[i].d_tag = DT_PLTRELSZ;
  dynamic[i++].d_un.d_val = sizeof(Relocation);
  dynamic[i].d_tag = DT_PLTREL;
  dynamic[i++].d_un.d_val = kRelocationKind;
  if (options.terminate)
    dynamic[i].d_tag = DT_NULL;

  std::strcpy(At<char>(kStringOffset), "target_symbol");

  auto *symbols = At<ElfW(Sym)>(kSymbolOffset);
  symbols[1].st_name = options.symbol_name;

  auto *relocation = At<Relocation>(kRelocOffset);
  relocation->r_offset = options.slot_offset;
#if __SIZEOF_POINTER__ == 8
  relocation->r_info = ELF64_R_INFO(1, kImportType);
#else
  relocation->r_info = ELF32_R_INFO(1, kImportType);
#endif

  if (options.build_id) {
    auto *note = At<ElfW(Nhdr)>(kNoteOffset);
    note->n_namesz = 4;
    note->n_descsz = 4;
    note->n_type = NT_GNU_BUILD_ID;
    std::memcpy(note + 1, "GNU", 4);
    const uint8_t id[4] = {0xde, 0xad, 0xbe, 0xef};
    std::memcpy(reinterpret_cast<uint8_t *>(note + 1) + 4, id, sizeof(id));
  }

  return ElfImage{base, headers, kHeaderCount};
}

void TestFindsPltSlot() {
  const auto image = Build({});
  std::vector<ElfImportSlot> slots;
  CHECK(ElfFindImportSlots(image, "target_symbol", nullptr, DOBBY_IMPORT_PLT, slots));
  CHECK(slots.size() == 1);
  if (slots.size() == 1) {
    CHECK(slots[0].address == At<void *>(kSlotOffset));
    CHECK(slots[0].type == kImportType);
  }
}

void TestUnknownNameIsEmpty() {
  const auto image = Build({});
  std::vector<ElfImportSlot> slots;
  CHECK(ElfFindImportSlots(image, "missing_symbol", nullptr, DOBBY_IMPORT_PLT, slots));
  CHECK(slots.empty());
}

void TestMissingTerminatorRejected() {
  Options options;
  options.terminate = false;
  const auto image = Build(options);
  std::vector<ElfImportSlot> slots;
  CHECK(!ElfFindImportSlots(image, "target_symbol", nullptr, DOBBY_IMPORT_PLT, slots));
}

void TestOutOfRangeSymbolNameRejected() {
  Options options;
  options.symbol_name = 1000;
  const auto image = Build(options);
  std::vector<ElfImportSlot> slots;
  CHECK(!ElfFindImportSlots(image, "target_symbol", nullptr, DOBBY_IMPORT_PLT, slots));
}

void TestSlotOutsideImageRejected() {
  Options options;
  options.slot_offset = 0x8000;
  const auto image = Build(options);
  std::vector<ElfImportSlot> slots;
  CHECK(!ElfFindImportSlots(image, "target_symbol", nullptr, DOBBY_IMPORT_PLT, slots));
}

void TestBuildId() {
  std::vector<uint8_t> id;
  CHECK(ElfReadBuildId(Build({}), id));
  CHECK(id == std::vector<uint8_t>({0xde, 0xad, 0xbe, 0xef}));

  Options options;
  options.build_id = false;
  id.clear();
  CHECK(!ElfReadBuildId(Build(options), id));
  CHECK(id.empty());
}
} // namespace

int main() {
  TestFindsPltSlot();
  TestUnknownNameIsEmpty();
  TestMissingTerminatorRejected();
  TestOutOfRangeSymbolNameRejected();
  TestSlotOutsideImageRejected();
  TestBuildId();
  if (failures) {
    std::fprintf(stderr, "%d checks failed\n", failures);
    return 1;
  }
  std::printf("elf image: all checks passed\n");
  return 0;
}