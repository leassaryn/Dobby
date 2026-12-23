#ifndef DOBBY_RUNTIME_ELF_IMAGE_H
#define DOBBY_RUNTIME_ELF_IMAGE_H

#include <elf.h>
#include <link.h>

#include <cstddef>
#include <cstdint>
#include <vector>

// A read-only view of one loaded ELF image: its load bias and program headers.
// All parsing below works on this view, so it can be exercised with a synthetic
// image and without installing hooks.
struct ElfImage {
  uintptr_t base = 0;
  const ElfW(Phdr) *headers = nullptr;
  size_t header_count = 0;

  bool Contains(uintptr_t address, size_t length) const;
  uintptr_t Pointer(uintptr_t offset, size_t length) const;
};

struct ElfImportSlot {
  void **address;
  void *original;
  uint32_t type;
  uint16_t version;
};

// Walk the dynamic tables of `image` and collect the import slots of `name`.
// `version` optionally restricts the match; `flags` selects PLT and/or
// GLOB_DAT tables (DOBBY_IMPORT_*).
bool ElfFindImportSlots(const ElfImage &image, const char *name, const char *version, uint32_t flags,
                        std::vector<ElfImportSlot> &slots);

// Read the GNU build ID note, if the image has one.
bool ElfReadBuildId(const ElfImage &image, std::vector<uint8_t> &id);

#endif