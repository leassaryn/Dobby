#include "runtime/elf_image.h"
#include "runtime/elf_symbols.h"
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
constexpr size_t kGnuHashOffset = 0x480;
constexpr size_t kSysvHashOffset = 0x4c0;
constexpr size_t kVersymOffset = 0x500;
constexpr size_t kVerdefOffset = 0x520;
constexpr uint32_t kVersionNameOffset = 16;
constexpr uint16_t kVersionIndex = 2;
constexpr size_t kHeaderCount = 3;
constexpr size_t kStringSize = 64;
constexpr uintptr_t kSymbolValue = 0x1234;
constexpr size_t kSymbolSize = 16;

uint32_t GnuHash(const char *name) {
  uint32_t hash = 5381;
  while (*name)
    hash = hash * 33 + static_cast<uint8_t>(*name++);
  return hash;
}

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

enum class HashTable { None, Gnu, Sysv };

struct Options {
  bool terminate = true;
  bool build_id = true;
  int symbol_name = 0;
  uintptr_t slot_offset = kSlotOffset;
  HashTable hash = HashTable::Gnu;
  bool hash_outside = false;
  uint16_t symbol_section = 1;
  bool versioned = false;
  bool versym_outside = false;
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
  if (options.hash == HashTable::Gnu) {
    dynamic[i].d_tag = DT_GNU_HASH;
    dynamic[i++].d_un.d_ptr = options.hash_outside ? 0x8000 : kGnuHashOffset;
  } else if (options.hash == HashTable::Sysv) {
    dynamic[i].d_tag = DT_HASH;
    dynamic[i++].d_un.d_ptr = options.hash_outside ? 0x8000 : kSysvHashOffset;
  }
  if (options.versioned) {
    dynamic[i].d_tag = DT_VERSYM;
    dynamic[i++].d_un.d_ptr = options.versym_outside ? 0x8000 : kVersymOffset;
    dynamic[i].d_tag = DT_VERDEF;
    dynamic[i++].d_un.d_ptr = kVerdefOffset;
    dynamic[i].d_tag = DT_VERDEFNUM;
    dynamic[i++].d_un.d_val = 1;
  }
  if (options.terminate)
    dynamic[i].d_tag = DT_NULL;
  headers[1].p_memsz = (i + (options.terminate ? 1 : 0)) * sizeof(ElfW(Dyn));

  std::strcpy(At<char>(kStringOffset), "target_symbol");
  std::strcpy(At<char>(kStringOffset) + kVersionNameOffset, "DOBBY_1.0");

  auto *symbols = At<ElfW(Sym)>(kSymbolOffset);
  symbols[1].st_name = options.symbol_name;
  symbols[1].st_value = kSymbolValue;
  symbols[1].st_size = kSymbolSize;
  symbols[1].st_info = ELF64_ST_INFO(STB_GLOBAL, STT_FUNC);
  symbols[1].st_shndx = options.symbol_section;

  if (options.hash == HashTable::Gnu) {
    auto *gnu = At<uint32_t>(kGnuHashOffset);
    gnu[0] = 1; // nbuckets
    gnu[1] = 1; // symoffset
    gnu[2] = 1; // bloom_size
    gnu[3] = 0; // bloom_shift
    *At<ElfW(Addr)>(kGnuHashOffset + 4 * sizeof(uint32_t)) = ~ElfW(Addr){0};
    auto *buckets = At<uint32_t>(kGnuHashOffset + 4 * sizeof(uint32_t) + sizeof(ElfW(Addr)));
    buckets[0] = 1;
    buckets[1] = (GnuHash("target_symbol") & ~uint32_t{1}) | 1;
  } else if (options.hash == HashTable::Sysv) {
    auto *sysv = At<uint32_t>(kSysvHashOffset);
    sysv[0] = 1; // nbucket
    sysv[1] = 2; // nchain
    sysv[2] = 1; // bucket[0]
    sysv[4] = 0; // chain[1] terminates the bucket chain
  }

  if (options.versioned) {
    At<ElfW(Half)>(kVersymOffset)[1] = kVersionIndex;
    auto *definition = At<ElfW(Verdef)>(kVerdefOffset);
    definition->vd_version = 1;
    definition->vd_ndx = kVersionIndex;
    definition->vd_cnt = 1;
    definition->vd_aux = sizeof(ElfW(Verdef));
    auto *aux = reinterpret_cast<ElfW(Verdaux) *>(reinterpret_cast<uint8_t *>(definition) + sizeof(ElfW(Verdef)));
    aux->vda_name = kVersionNameOffset;
  }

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

  return ElfImage{base, std::span<const ElfW(Phdr)>(headers, kHeaderCount)};
}

void TestFindsPltSlot() {
  const auto image = Build({});
  std::vector<ElfImportSlot> slots;
  CHECK(ElfFindImportSlots(image, "target_symbol", {}, DOBBY_IMPORT_PLT, slots));
  CHECK(slots.size() == 1);
  if (slots.size() == 1) {
    CHECK(slots[0].address == At<void *>(kSlotOffset));
    CHECK(slots[0].type == kImportType);
  }
}

void TestUnknownNameIsEmpty() {
  const auto image = Build({});
  std::vector<ElfImportSlot> slots;
  CHECK(ElfFindImportSlots(image, "missing_symbol", {}, DOBBY_IMPORT_PLT, slots));
  CHECK(slots.empty());
}

void TestMissingTerminatorRejected() {
  Options options;
  options.terminate = false;
  const auto image = Build(options);
  std::vector<ElfImportSlot> slots;
  CHECK(!ElfFindImportSlots(image, "target_symbol", {}, DOBBY_IMPORT_PLT, slots));
}

void TestOutOfRangeSymbolNameRejected() {
  Options options;
  options.symbol_name = 1000;
  const auto image = Build(options);
  std::vector<ElfImportSlot> slots;
  CHECK(!ElfFindImportSlots(image, "target_symbol", {}, DOBBY_IMPORT_PLT, slots));
}

void TestSlotOutsideImageRejected() {
  Options options;
  options.slot_offset = 0x8000;
  const auto image = Build(options);
  std::vector<ElfImportSlot> slots;
  CHECK(!ElfFindImportSlots(image, "target_symbol", {}, DOBBY_IMPORT_PLT, slots));
}

void TestBuildId() {
  const auto id = ElfReadBuildId(Build({}));
  CHECK(id && *id == std::vector<uint8_t>({0xde, 0xad, 0xbe, 0xef}));

  Options options;
  options.build_id = false;
  CHECK(!ElfReadBuildId(Build(options)));
}

void TestFindsGnuHashSymbol() {
  const auto symbol = ElfFindDynamicSymbol(Build({}), "target_symbol");
  CHECK(symbol && symbol->address == base + kSymbolValue);
  CHECK(symbol && symbol->size == kSymbolSize && symbol->type == STT_FUNC && symbol->bind == STB_GLOBAL);
  CHECK(symbol && symbol->section == 1);
}

void TestFindsSysvHashSymbol() {
  Options options;
  options.hash = HashTable::Sysv;
  const auto symbol = ElfFindDynamicSymbol(Build(options), "target_symbol");
  CHECK(symbol && symbol->address == base + kSymbolValue);
}

void TestUnknownSymbolIsEmpty() {
  CHECK(!ElfFindDynamicSymbol(Build({}), "missing_symbol"));
}

void TestNoHashTableIsEmpty() {
  Options options;
  options.hash = HashTable::None;
  CHECK(!ElfFindDynamicSymbol(Build(options), "target_symbol"));
}

void TestHashTableOutsideImageRejected() {
  Options options;
  options.hash_outside = true;
  CHECK(!ElfFindDynamicSymbol(Build(options), "target_symbol"));
}

void TestFindsVersionedSymbol() {
  Options options;
  options.versioned = true;
  CHECK(ElfFindDynamicSymbol(Build(options), "target_symbol", "DOBBY_1.0"));
  CHECK(!ElfFindDynamicSymbol(Build(options), "target_symbol", "DOBBY_2.0"));
  CHECK(ElfFindDynamicSymbol(Build(options), "target_symbol"));
  CHECK(!ElfFindDynamicSymbol(Build({}), "target_symbol", "DOBBY_1.0"));
}

void TestVersymOutsideImageRejected() {
  Options options;
  options.versioned = true;
  options.versym_outside = true;
  CHECK(!ElfFindDynamicSymbol(Build(options), "target_symbol", "DOBBY_1.0"));
}

void TestUndefinedSymbolIsEmpty() {
  Options options;
  options.hash = HashTable::Sysv;
  options.symbol_section = SHN_UNDEF;
  CHECK(!ElfFindDynamicSymbol(Build(options), "target_symbol"));
}
} // namespace

int main() {
  TestFindsPltSlot();
  TestUnknownNameIsEmpty();
  TestMissingTerminatorRejected();
  TestOutOfRangeSymbolNameRejected();
  TestSlotOutsideImageRejected();
  TestBuildId();
  TestFindsGnuHashSymbol();
  TestFindsSysvHashSymbol();
  TestUnknownSymbolIsEmpty();
  TestNoHashTableIsEmpty();
  TestHashTableOutsideImageRejected();
  TestFindsVersionedSymbol();
  TestVersymOutsideImageRejected();
  TestUndefinedSymbolIsEmpty();
  if (failures) {
    std::fprintf(stderr, "%d checks failed\n", failures);
    return 1;
  }
  std::printf("elf image: all checks passed\n");
  return 0;
}