#include "runtime/elf_image.h"

#include "dobby.h"
#include "runtime/plugin_support/packed_relocations.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <unordered_map>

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

namespace {

// RELR (DT_RELR) encodes only relative relocations, so it can never name an
// import slot. It is still walked and validated: a table that points outside
// the module is malformed and must be rejected rather than silently ignored.
bool ValidateRelr(const ElfImage &image, uintptr_t address, size_t size, size_t entry_size) {
  if (!size)
    return true;
  if (entry_size != sizeof(ElfW(Addr)) || size % entry_size)
    return false;
  const uintptr_t table = image.Pointer(address, size);
  if (!table)
    return false;
  const auto *entries = reinterpret_cast<const ElfW(Addr) *>(table);
  const size_t count = size / entry_size;
  uintptr_t where = 0;
  bool started = false;
  for (size_t i = 0; i < count; ++i) {
    const ElfW(Addr) entry = entries[i];
    if ((entry & 1) == 0) {
      where = entry;
      started = true;
      if (where > UINTPTR_MAX - image.base || !image.Contains(image.base + where, sizeof(void *)))
        return false;
      where += sizeof(void *);
    } else {
      // A bitmap entry can only follow an address entry.
      if (!started)
        return false;
      for (unsigned bit = 1; bit < 8 * sizeof(ElfW(Addr)); ++bit) {
        if (!(entry & (ElfW(Addr){1} << bit)))
          continue;
        const uintptr_t offset = where - sizeof(void *) + bit * sizeof(void *);
        if (offset > UINTPTR_MAX - image.base || !image.Contains(image.base + offset, sizeof(void *)))
          return false;
      }
      where += (8 * sizeof(ElfW(Addr)) - 1) * sizeof(void *);
    }
  }
  return true;
}

} // namespace

bool ElfFindImportSlots(const ElfImage &image, std::string_view name, std::string_view version, uint32_t flags,
                        std::vector<ElfImportSlot> &slots) {
  const ElfW(Dyn) *dynamic = nullptr;
  size_t count = 0;
  for (const auto &h : image.headers) {
    if (h.p_type == PT_DYNAMIC) {
      const auto address = image.Pointer(h.p_vaddr, h.p_memsz);
      if (!address)
        return false;
      dynamic = reinterpret_cast<const ElfW(Dyn) *>(address);
      count = h.p_memsz / sizeof(*dynamic);
      break;
    }
  }
  if (!dynamic)
    return false;
  uintptr_t strings = 0, symbols = 0, relocations = 0;
  size_t string_size = 0, relocation_size = 0, symbol_size = 0;
  ElfW(Sxword) kind = 0;
  uintptr_t rel = 0, rela = 0, versym = 0, verneed = 0;
  size_t rel_size = 0, rela_size = 0, verneed_count = 0;
  uintptr_t packed_rel = 0, packed_rela = 0, relr = 0;
  size_t packed_rel_size = 0, packed_rela_size = 0, relr_size = 0;
  size_t relr_entry = sizeof(ElfW(Addr));
  size_t relent = sizeof(ElfW(Rel)), relaent = sizeof(ElfW(Rela));
  bool terminated = false;
  for (size_t i = 0; i < count; ++i) {
    const auto &d = dynamic[i];
    if (d.d_tag == DT_NULL) {
      terminated = true;
      break;
    }
    switch (d.d_tag) {
    case 0x6000000f: // DT_ANDROID_REL
      packed_rel = d.d_un.d_ptr;
      break;
    case 0x60000010: // DT_ANDROID_RELSZ
      packed_rel_size = d.d_un.d_val;
      break;
    case 0x60000011: // DT_ANDROID_RELA
      packed_rela = d.d_un.d_ptr;
      break;
    case 0x60000012: // DT_ANDROID_RELASZ
      packed_rela_size = d.d_un.d_val;
      break;
    case 36:         // DT_RELR
    case 0x6fffe000: // DT_ANDROID_RELR (used by older Android linkers)
      relr = d.d_un.d_ptr;
      break;
    case 35:         // DT_RELRSZ
    case 0x6fffe001: // DT_ANDROID_RELRSZ
      relr_size = d.d_un.d_val;
      break;
    case 37:         // DT_RELRENT
    case 0x6fffe003: // DT_ANDROID_RELRENT
      relr_entry = d.d_un.d_val;
      break;
    case DT_REL:
      rel = d.d_un.d_ptr;
      break;
    case DT_RELSZ:
      rel_size = d.d_un.d_val;
      break;
    case DT_RELENT:
      relent = d.d_un.d_val;
      break;
    case DT_RELA:
      rela = d.d_un.d_ptr;
      break;
    case DT_RELASZ:
      rela_size = d.d_un.d_val;
      break;
    case DT_RELAENT:
      relaent = d.d_un.d_val;
      break;
    case DT_VERSYM:
      versym = d.d_un.d_ptr;
      break;
    case DT_VERNEED:
      verneed = d.d_un.d_ptr;
      break;
    case DT_VERNEEDNUM:
      verneed_count = d.d_un.d_val;
      break;
    case DT_STRTAB:
      strings = d.d_un.d_ptr;
      break;
    case DT_STRSZ:
      string_size = d.d_un.d_val;
      break;
    case DT_SYMTAB:
      symbols = d.d_un.d_ptr;
      break;
    case DT_SYMENT:
      symbol_size = d.d_un.d_val;
      break;
    case DT_JMPREL:
      relocations = d.d_un.d_ptr;
      break;
    case DT_PLTRELSZ:
      relocation_size = d.d_un.d_val;
      break;
    case DT_PLTREL:
      kind = d.d_un.d_val;
      break;
    }
  }
  if (!terminated || symbol_size != sizeof(ElfW(Sym)))
    return false;
  strings = image.Pointer(strings, string_size);
  symbols = image.Pointer(symbols, sizeof(ElfW(Sym)));
  if (!strings || !symbols || !string_size)
    return false;
  std::unordered_map<uint16_t, std::string> versions;
  if (versym) {
    versym = image.Pointer(versym, sizeof(ElfW(Half)));
    if (!versym)
      return false;
  }
  if (verneed_count) {
    if (verneed_count > 65535)
      return false;
    uintptr_t need = image.Pointer(verneed, sizeof(ElfW(Verneed)));
    for (size_t n = 0; n < verneed_count; ++n) {
      if (!image.Contains(need, sizeof(ElfW(Verneed))))
        return false;
      const auto &v = *reinterpret_cast<const ElfW(Verneed) *>(need);
      if (v.vn_version != 1 || v.vn_aux > UINTPTR_MAX - need)
        return false;
      uintptr_t aux = need + v.vn_aux;
      for (size_t k = 0; k < v.vn_cnt; ++k) {
        if (!image.Contains(aux, sizeof(ElfW(Vernaux))))
          return false;
        const auto &a = *reinterpret_cast<const ElfW(Vernaux) *>(aux);
        if (a.vna_name >= string_size)
          return false;
        const char *version_name = reinterpret_cast<const char *>(strings + a.vna_name);
        if (!memchr(version_name, 0, string_size - a.vna_name))
          return false;
        versions[a.vna_other & 0x7fff] = version_name;
        if (k + 1 < v.vn_cnt && (!a.vna_next || a.vna_next > UINTPTR_MAX - aux))
          return false;
        aux += a.vna_next;
      }
      if (n + 1 < verneed_count && (!v.vn_next || v.vn_next > UINTPTR_MAX - need))
        return false;
      need += v.vn_next;
    }
  }
  struct Table {
    uintptr_t address;
    size_t size;
    bool rela;
    bool plt;
  };
  std::vector<Table> tables;
  if ((flags & DOBBY_IMPORT_PLT) && relocation_size) {
    if (kind != DT_REL && kind != DT_RELA)
      return false;
    tables.push_back({relocations, relocation_size, kind == DT_RELA, true});
  }
  if (flags & DOBBY_IMPORT_GLOB_DAT) {
    if (rel_size) {
      if (relent != sizeof(ElfW(Rel)))
        return false;
      tables.push_back({rel, rel_size, false, false});
    }
    if (rela_size) {
      if (relaent != sizeof(ElfW(Rela)))
        return false;
      tables.push_back({rela, rela_size, true, false});
    }
  }
  auto accept = [&](uint64_t offset, uint64_t info, bool plt) -> bool {
#if __SIZEOF_POINTER__ == 8
    const size_t symbol_index = ELF64_R_SYM(info);
    const auto type = ELF64_R_TYPE(info);
#else
    const size_t symbol_index = ELF32_R_SYM(info);
    const auto type = ELF32_R_TYPE(info);
#endif
#if defined(__aarch64__)
    constexpr auto jump_slot = R_AARCH64_JUMP_SLOT, glob_dat = R_AARCH64_GLOB_DAT;
#elif defined(__arm__)
    constexpr auto jump_slot = R_ARM_JUMP_SLOT, glob_dat = R_ARM_GLOB_DAT;
#else
#error "Dobby supports only ARM and ARM64"
#endif
    if (type != (plt ? jump_slot : glob_dat))
      return true;
    if (symbol_index > (UINTPTR_MAX - symbols) / sizeof(ElfW(Sym)))
      return false;
    const uintptr_t address = symbols + symbol_index * sizeof(ElfW(Sym));
    if (!image.Contains(address, sizeof(ElfW(Sym))))
      return false;
    const auto &symbol = *reinterpret_cast<const ElfW(Sym) *>(address);
    if (symbol.st_name >= string_size)
      return false;
    const char *symbol_name = reinterpret_cast<const char *>(strings + symbol.st_name);
    if (!memchr(symbol_name, 0, string_size - symbol.st_name))
      return false;
    if (name != std::string_view(symbol_name))
      return true;
    uint16_t version_index = 0;
    if (versym) {
      if (symbol_index > (UINTPTR_MAX - versym) / sizeof(ElfW(Half)))
        return false;
      const auto vaddr = versym + symbol_index * sizeof(ElfW(Half));
      if (!image.Contains(vaddr, sizeof(ElfW(Half))))
        return false;
      version_index = *reinterpret_cast<const ElfW(Half) *>(vaddr) & 0x7fff;
    }
    if (!version.empty()) {
      const auto v = versions.find(version_index);
      if (v == versions.end() || std::string_view(v->second) != version)
        return true;
    }
    if (offset > UINTPTR_MAX - image.base)
      return false;
    auto *slot = reinterpret_cast<void **>(image.base + offset);
    if (reinterpret_cast<uintptr_t>(slot) % alignof(void *) ||
        !image.Contains(reinterpret_cast<uintptr_t>(slot), sizeof(void *)))
      return false;
    if (std::any_of(slots.begin(), slots.end(), [&](const ElfImportSlot &s) { return s.address == slot; }))
      return true;
    slots.push_back({slot, __atomic_load_n(slot, __ATOMIC_ACQUIRE), static_cast<uint32_t>(type), version_index});
    return true;
  };
  for (auto table : tables) {
    const size_t stride = table.rela ? sizeof(ElfW(Rela)) : sizeof(ElfW(Rel));
    relocations = image.Pointer(table.address, table.size);
    if (!relocations || table.size % stride)
      return false;
    for (size_t i = 0; i < table.size / stride; ++i) {
      ElfW(Addr) offset;
      ElfW(Xword) info;
      if (table.rela) {
        auto &r = reinterpret_cast<const ElfW(Rela) *>(relocations)[i];
        offset = r.r_offset;
        info = r.r_info;
      } else {
        auto &r = reinterpret_cast<const ElfW(Rel) *>(relocations)[i];
        offset = r.r_offset;
        info = r.r_info;
      }
      if (!accept(offset, info, table.plt))
        return false;
    }
  }
  if (!ValidateRelr(image, relr, relr_size, relr_entry))
    return false;
  if (flags & DOBBY_IMPORT_GLOB_DAT) {
    for (const auto &table :
         {Table{packed_rel, packed_rel_size, false, false}, Table{packed_rela, packed_rela_size, true, false}}) {
      if (!table.size)
        continue;
      const auto address = image.Pointer(table.address, table.size);
      if (!address ||
          !dobby::VisitPacked(std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(address), table.size),
                              table.rela, sizeof(void *) * 8,
                              [&](uint64_t offset, uint64_t info, int64_t) { return accept(offset, info, false); }))
        return false;
    }
  }
  return true;
}

namespace {

uint32_t GnuHash(std::string_view name) {
  uint32_t hash = 5381;
  for (const char c : name)
    hash = hash * 33 + static_cast<uint8_t>(c);
  return hash;
}

} // namespace

std::optional<ElfSymbol> ElfFindDynamicSymbol(const ElfImage &image, std::string_view name, std::string_view version) {
  if (name.empty())
    return std::nullopt;
  const ElfW(Dyn) *dynamic = nullptr;
  size_t count = 0;
  for (const auto &h : image.headers) {
    if (h.p_type != PT_DYNAMIC)
      continue;
    const auto address = image.Pointer(h.p_vaddr, h.p_memsz);
    if (!address)
      return std::nullopt;
    dynamic = reinterpret_cast<const ElfW(Dyn) *>(address);
    count = h.p_memsz / sizeof(*dynamic);
    break;
  }
  if (!dynamic)
    return std::nullopt;
  uintptr_t symbols = 0, strings = 0, gnu_hash_table = 0, sysv_hash_table = 0;
  uintptr_t versym = 0, verdef = 0;
  size_t string_size = 0, symbol_size = 0, verdef_count = 0;
  bool terminated = false;
  for (size_t i = 0; i < count; ++i) {
    const auto &d = dynamic[i];
    if (d.d_tag == DT_NULL) {
      terminated = true;
      break;
    }
    switch (d.d_tag) {
    case DT_SYMTAB:
      symbols = d.d_un.d_ptr;
      break;
    case DT_STRTAB:
      strings = d.d_un.d_ptr;
      break;
    case DT_STRSZ:
      string_size = d.d_un.d_val;
      break;
    case DT_SYMENT:
      symbol_size = d.d_un.d_val;
      break;
    case DT_GNU_HASH:
      gnu_hash_table = d.d_un.d_ptr;
      break;
    case DT_HASH:
      sysv_hash_table = d.d_un.d_ptr;
      break;
    case DT_VERSYM:
      versym = d.d_un.d_ptr;
      break;
    case DT_VERDEF:
      verdef = d.d_un.d_ptr;
      break;
    case DT_VERDEFNUM:
      verdef_count = d.d_un.d_val;
      break;
    }
  }
  if (!terminated || symbol_size != sizeof(ElfW(Sym)) || !string_size)
    return std::nullopt;
  strings = image.Pointer(strings, string_size);
  symbols = image.Pointer(symbols, sizeof(ElfW(Sym)));
  if (gnu_hash_table)
    gnu_hash_table = image.Pointer(gnu_hash_table, 4 * sizeof(uint32_t));
  if (sysv_hash_table)
    sysv_hash_table = image.Pointer(sysv_hash_table, 2 * sizeof(uint32_t));
  if (versym)
    versym = image.Pointer(versym, sizeof(ElfW(Half)));
  if (verdef_count > 65535)
    return std::nullopt;
  if (verdef_count)
    verdef = image.Pointer(verdef, sizeof(ElfW(Verdef)));
  if (!symbols || !strings || (!gnu_hash_table && !sysv_hash_table))
    return std::nullopt;
  if (!version.empty() && (!versym || !verdef))
    return std::nullopt;
  const char *string_table = reinterpret_cast<const char *>(strings);

  // Version definitions of this image, keyed by the DT_VERSYM index. Only the
  // first name of each definition is the version name.
  std::unordered_map<uint16_t, std::string_view> version_names;
  if (!version.empty()) {
    uintptr_t definition = verdef;
    for (size_t n = 0; n < verdef_count; ++n) {
      if (!image.Contains(definition, sizeof(ElfW(Verdef))))
        return std::nullopt;
      const auto &v = *reinterpret_cast<const ElfW(Verdef) *>(definition);
      if (v.vd_version != 1 || v.vd_aux > UINTPTR_MAX - definition)
        return std::nullopt;
      uintptr_t aux = definition + v.vd_aux;
      for (size_t k = 0; k < v.vd_cnt; ++k) {
        if (!image.Contains(aux, sizeof(ElfW(Verdaux))))
          return std::nullopt;
        const auto &a = *reinterpret_cast<const ElfW(Verdaux) *>(aux);
        if (a.vda_name >= string_size)
          return std::nullopt;
        const char *version_name = string_table + a.vda_name;
        if (!memchr(version_name, 0, string_size - a.vda_name))
          return std::nullopt;
        if (k == 0)
          version_names[v.vd_ndx & 0x7fff] = version_name;
        if (k + 1 < v.vd_cnt && (!a.vda_next || a.vda_next > UINTPTR_MAX - aux))
          return std::nullopt;
        aux += a.vda_next;
      }
      if (n + 1 < verdef_count && (!v.vd_next || v.vd_next > UINTPTR_MAX - definition))
        return std::nullopt;
      definition += v.vd_next;
    }
  }

  // Returns the symbol when index names `name` and it is a defined
  // function/object/notype, false for a different or unusable symbol, and
  // nullopt when the entry lies outside the image or is otherwise malformed.
  auto match = [&](size_t index) -> std::optional<ElfSymbol> {
    if (index > (UINTPTR_MAX - symbols) / sizeof(ElfW(Sym)))
      return std::nullopt;
    const uintptr_t address = symbols + index * sizeof(ElfW(Sym));
    if (!image.Contains(address, sizeof(ElfW(Sym))))
      return std::nullopt;
    const auto &symbol = *reinterpret_cast<const ElfW(Sym) *>(address);
    if (symbol.st_name >= string_size)
      return std::nullopt;
    if (!image.Contains(strings + symbol.st_name, 1))
      return std::nullopt;
    const char *symbol_name = string_table + symbol.st_name;
    if (!memchr(symbol_name, 0, string_size - symbol.st_name))
      return std::nullopt;
#if __SIZEOF_POINTER__ == 8
    const unsigned type = ELF64_ST_TYPE(symbol.st_info);
    const unsigned bind = ELF64_ST_BIND(symbol.st_info);
#else
    const unsigned type = ELF32_ST_TYPE(symbol.st_info);
    const unsigned bind = ELF32_ST_BIND(symbol.st_info);
#endif
    if (name != std::string_view(symbol_name) || symbol.st_shndx == SHN_UNDEF ||
        (type != STT_FUNC && type != STT_OBJECT && type != STT_NOTYPE))
      return std::nullopt;
    if (!version.empty()) {
      if (index > (UINTPTR_MAX - versym) / sizeof(ElfW(Half)))
        return std::nullopt;
      const uintptr_t entry = versym + index * sizeof(ElfW(Half));
      if (!image.Contains(entry, sizeof(ElfW(Half))))
        return std::nullopt;
      const auto found = version_names.find(*reinterpret_cast<const ElfW(Half) *>(entry) & 0x7fff);
      if (found == version_names.end() || version != found->second)
        return std::nullopt;
    }
    if (symbol.st_value > UINTPTR_MAX - image.base)
      return std::nullopt;
    return ElfSymbol{image.base + symbol.st_value, static_cast<size_t>(symbol.st_size), static_cast<uint8_t>(type),
                     static_cast<uint8_t>(bind), static_cast<uint16_t>(symbol.st_shndx)};
  };

  if (gnu_hash_table) {
    if (!image.Contains(gnu_hash_table, 4 * sizeof(uint32_t)))
      return std::nullopt;
    const auto *header = reinterpret_cast<const uint32_t *>(gnu_hash_table);
    const uint32_t bucket_count = header[0];
    const uint32_t symbol_offset = header[1];
    const uint32_t bloom_size = header[2];
    const uint32_t bloom_shift = header[3];
    if (!bucket_count || !bloom_size)
      return std::nullopt;
    const uint64_t bloom_bytes = uint64_t{bloom_size} * sizeof(ElfW(Addr));
    if (gnu_hash_table > UINTPTR_MAX - 4 * sizeof(uint32_t) ||
        bloom_bytes > UINTPTR_MAX - gnu_hash_table - 4 * sizeof(uint32_t))
      return std::nullopt;
    const uintptr_t bloom = gnu_hash_table + 4 * sizeof(uint32_t);
    const uintptr_t buckets = bloom + bloom_bytes;
    if (!image.Contains(bloom, bloom_bytes) || !image.Contains(buckets, uint64_t{bucket_count} * sizeof(uint32_t)))
      return std::nullopt;

    const uint32_t hash = GnuHash(name);
    constexpr uint32_t bits = 8 * sizeof(ElfW(Addr));
    const auto &bloom_word = reinterpret_cast<const ElfW(Addr) *>(bloom)[(hash / bits) % bloom_size];
    const ElfW(Addr) bit = ElfW(Addr){1} << (hash % bits);
    const ElfW(Addr) mask = bit | (ElfW(Addr){1} << ((hash >> bloom_shift) % bits));
    if ((bloom_word & mask) != mask)
      return std::nullopt;
    const uint32_t bucket = reinterpret_cast<const uint32_t *>(buckets)[hash % bucket_count];
    if (bucket < symbol_offset)
      return std::nullopt;
    uint32_t index = bucket;
    for (;;) {
      const uint64_t chain_address = uint64_t{buckets} + uint64_t{bucket_count} * sizeof(uint32_t) +
                                     uint64_t{index - symbol_offset} * sizeof(uint32_t);
      if (chain_address > UINTPTR_MAX || !image.Contains(static_cast<uintptr_t>(chain_address), sizeof(uint32_t)))
        return std::nullopt;
      const uint32_t chain = *reinterpret_cast<const uint32_t *>(static_cast<uintptr_t>(chain_address));
      if ((chain | 1) == (hash | 1)) {
        if (auto symbol = match(index))
          return symbol;
      }
      if (chain & 1)
        return std::nullopt;
      ++index;
    }
  }

  if (!image.Contains(sysv_hash_table, 2 * sizeof(uint32_t)))
    return std::nullopt;
  const auto *header = reinterpret_cast<const uint32_t *>(sysv_hash_table);
  const uint32_t bucket_count = header[0];
  const uint32_t chain_count = header[1];
  if (!bucket_count || !chain_count)
    return std::nullopt;
  const uint64_t buckets = uint64_t{sysv_hash_table} + 2 * sizeof(uint32_t);
  const uint64_t chains = buckets + uint64_t{bucket_count} * sizeof(uint32_t);
  if (chains > UINTPTR_MAX || !image.Contains(static_cast<uintptr_t>(buckets), bucket_count * sizeof(uint32_t)) ||
      !image.Contains(static_cast<uintptr_t>(chains), chain_count * sizeof(uint32_t)))
    return std::nullopt;
  uint32_t index = reinterpret_cast<const uint32_t *>(buckets)[GnuHash(name) % bucket_count];
  for (uint32_t steps = 0; index != STN_UNDEF && steps < chain_count; ++steps) {
    if (index >= chain_count)
      return std::nullopt;
    if (auto symbol = match(index))
      return symbol;
    index = reinterpret_cast<const uint32_t *>(chains)[index];
  }
  return std::nullopt;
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