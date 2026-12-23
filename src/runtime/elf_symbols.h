#ifndef DOBBY_RUNTIME_ELF_SYMBOLS_H
#define DOBBY_RUNTIME_ELF_SYMBOLS_H

#include "runtime/elf_image.h"

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

// Symbol-resolution policy on top of the read-only ElfImage view: matching a
// requested name and version against import relocations or dynamic symbols.

struct ElfImportSlot {
  void **address;
  void *original;
  uint32_t type;
  uint16_t version;
};

// Walk the dynamic tables of 'image' and collect the import slots of 'name'.
// 'version' optionally restricts the match; 'flags' selects PLT and/or
// GLOB_DAT tables (DOBBY_IMPORT_*).
bool ElfFindImportSlots(const ElfImage &image, std::string_view name, std::string_view version, uint32_t flags,
                        std::vector<ElfImportSlot> &slots);

// One symbol from the dynamic symbol table of a loaded image.
struct ElfSymbol {
  uintptr_t address; // load bias plus st_value
  size_t size;
  uint8_t type;     // STT_*
  uint8_t bind;     // STB_*
  uint16_t section; // st_shndx
};

// Look up a defined function, object or notype symbol by name through the
// image's GNU hash (DT_GNU_HASH) or SysV hash (DT_HASH) table. Returns
// nullopt when the name is absent or the tables are malformed. Without a hash
// table the dynamic symbol table has no known extent, so it is not scanned
// linearly. A non-empty 'version' also requires the symbol's DT_VERDEF version
// name to match; the hidden bit of DT_VERSYM is ignored.
std::optional<ElfSymbol> ElfFindDynamicSymbol(const ElfImage &image, std::string_view name,
                                              std::string_view version = {});

#endif
