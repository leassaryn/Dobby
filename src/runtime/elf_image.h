#ifndef DOBBY_RUNTIME_ELF_IMAGE_H
#define DOBBY_RUNTIME_ELF_IMAGE_H

#include <elf.h>
#include <link.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// A read-only view of one loaded ELF image: its load bias and program headers.
// All parsing below works on this view, so it can be exercised with a synthetic
// image and without installing hooks.
struct ElfImage {
  uintptr_t base = 0;
  std::span<const ElfW(Phdr)> headers;

  bool Contains(uintptr_t address, size_t length) const;
  uintptr_t Pointer(uintptr_t offset, size_t length) const;
};

// Read the GNU build ID note, if the image has one.
std::optional<std::vector<uint8_t>> ElfReadBuildId(const ElfImage &image);

#endif