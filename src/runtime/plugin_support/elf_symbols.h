#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <elf.h>
#include <link.h>
#include <optional>
#include <span>
#include <string_view>

namespace dobby {
// File offsets are never dereferenced until both the offset and extent are checked.
inline std::optional<uintptr_t> FindFileSymbol(std::span<const uint8_t> bytes, std::string_view name) {
  if (bytes.size() < sizeof(ElfW(Ehdr)) || name.empty())
    return std::nullopt;
  ElfW(Ehdr) header;
  memcpy(&header, bytes.data(), sizeof(header));
  if (memcmp(header.e_ident, ELFMAG, SELFMAG) ||
      header.e_ident[EI_CLASS] != (sizeof(void *) == 8 ? ELFCLASS64 : ELFCLASS32) ||
      header.e_ident[EI_DATA] != ELFDATA2LSB || header.e_ident[EI_VERSION] != EV_CURRENT ||
      (header.e_type != ET_DYN && header.e_type != ET_EXEC) || header.e_shentsize != sizeof(ElfW(Shdr)) ||
      !header.e_shnum)
    return std::nullopt;
  auto contains = [&](uint64_t offset, uint64_t length) {
    return offset <= bytes.size() && length <= bytes.size() - offset;
  };
  if (!contains(header.e_shoff, uint64_t(header.e_shnum) * sizeof(ElfW(Shdr))))
    return std::nullopt;
  auto section = [&](size_t index) {
    ElfW(Shdr) result;
    memcpy(&result, bytes.data() + header.e_shoff + index * sizeof(result), sizeof(result));
    return result;
  };
  for (size_t index = 0; index < header.e_shnum; ++index) {
    const auto symbols = section(index);
    if (symbols.sh_type != SHT_SYMTAB && symbols.sh_type != SHT_DYNSYM)
      continue;
    if (symbols.sh_link >= header.e_shnum || symbols.sh_entsize != sizeof(ElfW(Sym)) ||
        symbols.sh_size % sizeof(ElfW(Sym)) || !contains(symbols.sh_offset, symbols.sh_size))
      return std::nullopt;
    const auto strings = section(symbols.sh_link);
    if (strings.sh_type != SHT_STRTAB || !contains(strings.sh_offset, strings.sh_size))
      return std::nullopt;
    for (size_t offset = 0; offset < symbols.sh_size; offset += sizeof(ElfW(Sym))) {
      ElfW(Sym) symbol;
      memcpy(&symbol, bytes.data() + symbols.sh_offset + offset, sizeof(symbol));
      const unsigned type = ELF64_ST_TYPE(symbol.st_info);
      if (symbol.st_shndx == SHN_UNDEF || symbol.st_shndx >= SHN_LORESERVE ||
          (type != STT_FUNC && type != STT_OBJECT && type != STT_NOTYPE))
        continue;
      if (symbol.st_shndx >= header.e_shnum || symbol.st_name >= strings.sh_size)
        return std::nullopt;
      const char *candidate = reinterpret_cast<const char *>(bytes.data() + strings.sh_offset + symbol.st_name);
      if (!memchr(candidate, 0, strings.sh_size - symbol.st_name))
        return std::nullopt;
      if (name == candidate)
        return symbol.st_value;
    }
  }
  return std::nullopt;
}
} // namespace dobby