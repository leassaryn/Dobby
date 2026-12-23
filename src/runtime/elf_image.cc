#include "runtime/elf_image.h"

#include <cstring>

bool ElfImage::Contains(uintptr_t address, size_t length) const {
  if (length > UINTPTR_MAX - address)
    return false;
  for (const auto &h : headers) {
    if (h.p_type != PT_LOAD || !(h.p_flags & PF_R) || h.p_vaddr > UINTPTR_MAX - base)
      continue;
    const uintptr_t start = base + h.p_vaddr;
    if (h.p_memsz > UINTPTR_MAX - start)
      continue;
    if (address >= start && address + length <= start + h.p_memsz)
      return true;
  }
  return false;
}

uintptr_t ElfImage::Pointer(uintptr_t offset, size_t length) const {
  if (offset <= UINTPTR_MAX - base && Contains(base + offset, length))
    return base + offset;
  // Some native-development ELF loaders relocate DT_* pointers in place.
  return Contains(offset, length) ? offset : 0;
}

std::optional<std::vector<uint8_t>> ElfReadBuildId(const ElfImage &image) {
  for (const auto &header : image.headers) {
    if (header.p_type != PT_NOTE)
      continue;
    const auto start = image.Pointer(header.p_vaddr, header.p_memsz);
    if (!start)
      continue;
    size_t cursor = 0;
    while (header.p_memsz - cursor >= sizeof(ElfW(Nhdr))) {
      ElfW(Nhdr) note;
      memcpy(&note, reinterpret_cast<void *>(start + cursor), sizeof(note));
      cursor += sizeof(note);
      const uint64_t name_size = (uint64_t(note.n_namesz) + 3) & ~uint64_t{3};
      const uint64_t desc_size = (uint64_t(note.n_descsz) + 3) & ~uint64_t{3};
      if (name_size > header.p_memsz - cursor || desc_size > header.p_memsz - cursor - name_size)
        return std::nullopt;
      if (note.n_type == NT_GNU_BUILD_ID && note.n_namesz == 4 && note.n_descsz && note.n_descsz <= 64 &&
          !memcmp(reinterpret_cast<void *>(start + cursor), "GNU", 4)) {
        const auto *bytes = reinterpret_cast<const uint8_t *>(start + cursor + name_size);
        return std::vector<uint8_t>(bytes, bytes + note.n_descsz);
      }
      cursor += name_size + desc_size;
    }
  }
  return std::nullopt;
}