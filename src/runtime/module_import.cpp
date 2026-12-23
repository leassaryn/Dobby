#include "support/dobby_internal.h"
#include "support/diagnostics.h"
#include "core/interceptor.h"
#include "core/hook_lifecycle.h"
#include "runtime/PluginSupport/packed_relocations.h"
#include <dlfcn.h>
#include <link.h>
#include <elf.h>
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>
#include <limits>
#include <algorithm>
#include <cstdlib>

namespace {
struct Module {
  void *pin = nullptr;
  uintptr_t base = 0;
  std::string path;
  std::vector<ElfW(Phdr)> headers;
  ~Module() {
    InternalLoaderScope scope;
    if (pin)
      dlclose(pin);
  }
  bool Contains(uintptr_t address, size_t length) const {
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
  uintptr_t Pointer(uintptr_t offset, size_t length) const {
    if (offset <= UINTPTR_MAX - base && Contains(base + offset, length))
      return base + offset;
    // Some native-development ELF loaders relocate DT_* pointers in place.
    return Contains(offset, length) ? offset : 0;
  }
};
struct Search {
  const char *name;
  Module *module;
  size_t matches = 0;
};
int Find(struct dl_phdr_info *info, size_t, void *context) {
  auto &search = *static_cast<Search *>(context);
  const char *path = info->dlpi_name;
  if (!path || !*path)
    return 0;
  const char *basename = strrchr(path, '/');
  basename = basename ? basename + 1 : path;
  if (strcmp(search.name, path) && (strchr(search.name, '/') || strcmp(search.name, basename)))
    return 0;
  ++search.matches;
  search.module->base = info->dlpi_addr;
  search.module->path = path;
  search.module->headers.assign(info->dlpi_phdr, info->dlpi_phdr + info->dlpi_phnum);
  return 0;
}
std::shared_ptr<Module> Acquire(const char *name) {
  if (!name || !*name) {
    DobbySetError(DOBBY_ERROR_INVALID_ARGUMENT);
    return {};
  }
  std::string normalized = name;
  if (strchr(name, '/')) {
    std::unique_ptr<char, decltype(&free)> resolved(realpath(name, nullptr), &free);
    if (resolved)
      normalized = resolved.get();
  }
  auto module = std::make_shared<Module>();
  Search search{normalized.c_str(), module.get()};
  dl_iterate_phdr(Find, &search);
  if (search.matches != 1) {
    DobbySetError(search.matches ? DOBBY_ERROR_CONFLICT : DOBBY_ERROR_NOT_FOUND);
    return {};
  }
  InternalLoaderScope loader_scope;
  module->pin = dlopen(module->path.c_str(), RTLD_NOW | RTLD_NOLOAD);
  if (!module->pin) {
    DobbySetError(DOBBY_ERROR_NOT_FOUND);
    return {};
  }
  // Refresh the identity while pinned, before dereferencing any dynamic data.
  const std::string exact = module->path;
  Search refresh{exact.c_str(), module.get()};
  dl_iterate_phdr(Find, &refresh);
  if (refresh.matches != 1) {
    DobbySetError(DOBBY_ERROR_NOT_FOUND);
    return {};
  }
  return module;
}
struct Slot {
  void **address;
  void *original;
  bool applied = false;
  uint32_t type = 0;
  uint16_t version = 0;
};
struct Import {
  std::shared_ptr<Module> module;
  void *replacement;
  std::vector<Slot> slots;
};
auto &Modules() {
  static std::unordered_map<uint64_t, std::shared_ptr<Module>> values;
  return values;
}
auto &Imports() {
  static std::unordered_map<uint64_t, Import> values;
  return values;
}

// RELR (DT_RELR) encodes only relative relocations, so it can never name an
// import slot. It is still walked and validated: a table that points outside
// the module is malformed and must be rejected rather than silently ignored.
bool ValidateRelr(const Module &module, uintptr_t address, size_t size, size_t entry_size) {
  if (!size)
    return true;
  if (entry_size != sizeof(ElfW(Addr)) || size % entry_size)
    return false;
  const uintptr_t table = module.Pointer(address, size);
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
      if (where > UINTPTR_MAX - module.base || !module.Contains(module.base + where, sizeof(void *)))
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
        if (offset > UINTPTR_MAX - module.base || !module.Contains(module.base + offset, sizeof(void *)))
          return false;
      }
      where += (8 * sizeof(ElfW(Addr)) - 1) * sizeof(void *);
    }
  }
  return true;
}
uint64_t next_module = 1, next_import = 1;

bool Slots(const Module &module, const char *name, const char *version, uint32_t flags, std::vector<Slot> &slots) {
  const ElfW(Dyn) *dynamic = nullptr;
  size_t count = 0;
  for (const auto &h : module.headers) {
    if (h.p_type == PT_DYNAMIC) {
      const auto address = module.Pointer(h.p_vaddr, h.p_memsz);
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
  strings = module.Pointer(strings, string_size);
  symbols = module.Pointer(symbols, sizeof(ElfW(Sym)));
  if (!strings || !symbols || !string_size)
    return false;
  std::unordered_map<uint16_t, std::string> versions;
  if (versym) {
    versym = module.Pointer(versym, sizeof(ElfW(Half)));
    if (!versym)
      return false;
  }
  if (verneed_count) {
    if (verneed_count > 65535)
      return false;
    uintptr_t need = module.Pointer(verneed, sizeof(ElfW(Verneed)));
    for (size_t n = 0; n < verneed_count; ++n) {
      if (!module.Contains(need, sizeof(ElfW(Verneed))))
        return false;
      const auto &v = *reinterpret_cast<const ElfW(Verneed) *>(need);
      if (v.vn_version != 1 || v.vn_aux > UINTPTR_MAX - need)
        return false;
      uintptr_t aux = need + v.vn_aux;
      for (size_t k = 0; k < v.vn_cnt; ++k) {
        if (!module.Contains(aux, sizeof(ElfW(Vernaux))))
          return false;
        const auto &a = *reinterpret_cast<const ElfW(Vernaux) *>(aux);
        if (a.vna_name >= string_size)
          return false;
        const char *name = reinterpret_cast<const char *>(strings + a.vna_name);
        if (!memchr(name, 0, string_size - a.vna_name))
          return false;
        versions[a.vna_other & 0x7fff] = name;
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
    if (!module.Contains(address, sizeof(ElfW(Sym))))
      return false;
    const auto &symbol = *reinterpret_cast<const ElfW(Sym) *>(address);
    if (symbol.st_name >= string_size)
      return false;
    const char *symbol_name = reinterpret_cast<const char *>(strings + symbol.st_name);
    if (!memchr(symbol_name, 0, string_size - symbol.st_name))
      return false;
    if (strcmp(name, symbol_name))
      return true;
    uint16_t version_index = 0;
    if (versym) {
      if (symbol_index > (UINTPTR_MAX - versym) / sizeof(ElfW(Half)))
        return false;
      const auto vaddr = versym + symbol_index * sizeof(ElfW(Half));
      if (!module.Contains(vaddr, sizeof(ElfW(Half))))
        return false;
      version_index = *reinterpret_cast<const ElfW(Half) *>(vaddr) & 0x7fff;
    }
    if (version) {
      const auto v = versions.find(version_index);
      if (v == versions.end() || v->second != version)
        return true;
    }
    if (offset > UINTPTR_MAX - module.base)
      return false;
    auto *slot = reinterpret_cast<void **>(module.base + offset);
    if (reinterpret_cast<uintptr_t>(slot) % alignof(void *) ||
        !module.Contains(reinterpret_cast<uintptr_t>(slot), sizeof(void *)))
      return false;
    if (std::any_of(slots.begin(), slots.end(), [&](const Slot &s) { return s.address == slot; }))
      return true;
    slots.push_back({slot, __atomic_load_n(slot, __ATOMIC_ACQUIRE), false, static_cast<uint32_t>(type), version_index});
    return true;
  };
  for (auto table : tables) {
    const size_t stride = table.rela ? sizeof(ElfW(Rela)) : sizeof(ElfW(Rel));
    relocations = module.Pointer(table.address, table.size);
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
  if (!ValidateRelr(module, relr, relr_size, relr_entry))
    return false;
  if (flags & DOBBY_IMPORT_GLOB_DAT) {
    for (const auto &table :
         {Table{packed_rel, packed_rel_size, false, false}, Table{packed_rela, packed_rela_size, true, false}}) {
      if (!table.size)
        continue;
      const auto address = module.Pointer(table.address, table.size);
      if (!address ||
          !dobby::VisitPacked(reinterpret_cast<const void *>(address), table.size, table.rela, sizeof(void *) * 8,
                              [&](uint64_t offset, uint64_t info, int64_t) { return accept(offset, info, false); }))
        return false;
    }
  }
  return true;
}

bool Patch(Slot &slot, void *expected, void *value) {
  PatchScope patch(slot.address, sizeof(void *), DOBBY_PATCH_IMPORT);
  if (!patch.ready())
    return false;
  if (__atomic_load_n(slot.address, __ATOMIC_ACQUIRE) != expected) {
    DobbySetError(DOBBY_ERROR_CONFLICT);
    return false;
  }
  // Management is serialized; caller must keep importing code quiescent.
  const bool success =
      CodePatch(slot.address, reinterpret_cast<uint8_t *>(&value), sizeof(value)) == kMemoryOperationSuccess;
  if (success)
    patch.Applied();
  return success;
}
} // namespace

PUBLIC int DobbyAcquireModule(const char *name, DobbyModuleHandle *handle) {
  if (DobbyInPatchCoordinator())
    return DobbyFailure(DOBBY_ERROR_BUSY);
  DobbySetError(DOBBY_ERROR_NONE);
  if (!handle)
    return DobbyFailure(DOBBY_ERROR_INVALID_ARGUMENT);
  *handle = 0;
  auto module = Acquire(name);
  if (!module)
    return RS_FAILED;
  HookOperationGuard guard;
  if (!next_module)
    return DobbyFailure(DOBBY_ERROR_BUSY);
  *handle = next_module++;
  Modules().emplace(*handle, std::move(module));
  return DobbySuccess();
}
PUBLIC int DobbyQueryModule(DobbyModuleHandle handle, DobbyModuleInfo *info) {
  DobbySetError(DOBBY_ERROR_NONE);
  HookOperationGuard guard;
  if (!info || info->struct_size < sizeof(*info) || info->api_version != DOBBY_API_VERSION)
    return DobbyFailure(DOBBY_ERROR_INVALID_ARGUMENT);
  const auto it = Modules().find(handle);
  if (it == Modules().end())
    return DobbyFailure(DOBBY_ERROR_NOT_FOUND);
  *info = {sizeof(*info), DOBBY_API_VERSION, reinterpret_cast<void *>(it->second->base), it->second->path.c_str()};
  return DobbySuccess();
}
PUBLIC int DobbyReleaseModule(DobbyModuleHandle handle) {
  if (DobbyInPatchCoordinator())
    return DobbyFailure(DOBBY_ERROR_BUSY);
  DobbySetError(DOBBY_ERROR_NONE);
  std::shared_ptr<Module> module;
  {
    HookOperationGuard guard;
    auto it = Modules().find(handle);
    if (it == Modules().end())
      return DobbyFailure(DOBBY_ERROR_NOT_FOUND);
    struct Check {
      const Module *module;
      bool busy;
    } check{it->second.get(), false};
    Interceptor::SharedInstance()->Iterate(
        [](void *target, void *data) {
          auto &check = *static_cast<Check *>(data);
          DobbyHookInfo info{};
          info.struct_size = sizeof(info);
          if (DobbyQueryHook(target, &info) == RS_SUCCESS &&
              (check.module->Contains(reinterpret_cast<uintptr_t>(info.target) & ~uintptr_t{1}, 1) ||
               check.module->Contains(reinterpret_cast<uintptr_t>(info.replacement) & ~uintptr_t{1}, 1)))
            check.busy = true;
          return 0;
        },
        &check);
    for (const auto &[id, entry] : Imports())
      if (it->second->Contains(reinterpret_cast<uintptr_t>(entry.replacement) & ~uintptr_t{1}, 1))
        check.busy = true;
#ifdef DOBBY_HAS_LINKER_CALLBACK
    extern bool DobbyCallbacksUseRange(uintptr_t start, size_t size);
    for (const auto &h : it->second->headers)
      if (h.p_type == PT_LOAD && DobbyCallbacksUseRange(it->second->base + h.p_vaddr, h.p_memsz))
        check.busy = true;
#endif
    for (const auto &h : it->second->headers)
      if (h.p_type == PT_LOAD && DobbyCoordinatorUsesRange(it->second->base + h.p_vaddr, h.p_memsz))
        check.busy = true;
    extern bool DobbyDeferredUsesRange(uintptr_t, size_t);
    for (const auto &h : it->second->headers)
      if (h.p_type == PT_LOAD && DobbyDeferredUsesRange(it->second->base + h.p_vaddr, h.p_memsz))
        check.busy = true;
    if (check.busy)
      return DobbyFailure(DOBBY_ERROR_BUSY);
    module = std::move(it->second);
    Modules().erase(it);
  }
  module.reset();
  return DobbySuccess();
}
namespace {
bool BuildId(const Module &module, std::vector<uint8_t> &id) {
  for (const auto &header : module.headers) {
    if (header.p_type != PT_NOTE)
      continue;
    const auto start = module.Pointer(header.p_vaddr, header.p_memsz);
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
        return false;
      if (note.n_type == NT_GNU_BUILD_ID && note.n_namesz == 4 && note.n_descsz && note.n_descsz <= 64 &&
          !memcmp(reinterpret_cast<void *>(start + cursor), "GNU", 4)) {
        const auto *bytes = reinterpret_cast<const uint8_t *>(start + cursor + name_size);
        id.assign(bytes, bytes + note.n_descsz);
        return true;
      }
      cursor += name_size + desc_size;
    }
  }
  return false;
}
} // namespace
PUBLIC int DobbyGetModuleBuildId(DobbyModuleHandle handle, uint8_t *bytes, size_t capacity, size_t *size) {
  HookOperationGuard guard;
  if (!size || (!bytes && capacity))
    return DobbyFailure(DOBBY_ERROR_INVALID_ARGUMENT);
  *size = 0;
  const auto it = Modules().find(handle);
  if (it == Modules().end())
    return DobbyFailure(DOBBY_ERROR_NOT_FOUND);
  std::vector<uint8_t> id;
  if (!BuildId(*it->second, id))
    return DobbyFailure(DOBBY_ERROR_NOT_FOUND);
  *size = id.size();
  if (!bytes && !capacity)
    return DobbySuccess();
  if (capacity < id.size())
    return DobbyFailure(DOBBY_ERROR_PATCH_LIMIT);
  memcpy(bytes, id.data(), id.size());
  return DobbySuccess();
}
PUBLIC int DobbyResolveModuleAddress(DobbyModuleHandle handle, const DobbyAddressSpec *spec, void **address) {
  if (DobbyInPatchCoordinator())
    return DobbyFailure(DOBBY_ERROR_BUSY);
  if (!address || !spec || spec->struct_size < sizeof(*spec) || spec->api_version != DOBBY_API_VERSION ||
      spec->build_id_size > 64 || spec->expected_size > 64 || (spec->build_id_size && !spec->build_id) ||
      (spec->expected_size && !spec->expected_bytes) || (spec->symbol && !*spec->symbol))
    return DobbyFailure(DOBBY_ERROR_INVALID_ARGUMENT);
  *address = nullptr;
  std::shared_ptr<Module> pinned;
  {
    HookOperationGuard guard;
    const auto it = Modules().find(handle);
    if (it == Modules().end())
      return DobbyFailure(DOBBY_ERROR_NOT_FOUND);
    pinned = it->second;
  }
  const auto &module = *pinned;
  if (spec->build_id_size) {
    std::vector<uint8_t> id;
    if (!BuildId(module, id) || id.size() != spec->build_id_size || memcmp(id.data(), spec->build_id, id.size()))
      return DobbyFailure(DOBBY_ERROR_CONFLICT);
  }
  uintptr_t target;
  if (spec->symbol) {
    InternalLoaderScope scope;
    target = reinterpret_cast<uintptr_t>(dlsym(module.pin, spec->symbol));
#ifdef DOBBY_HAS_SYMBOL_RESOLVER
    if (!target || !module.Contains(target, 1))
      target = reinterpret_cast<uintptr_t>(DobbySymbolResolver(module.path.c_str(), spec->symbol));
#endif
  } else {
    if (spec->offset > UINTPTR_MAX - module.base)
      return DobbyFailure(DOBBY_ERROR_INVALID_ARGUMENT);
    target = module.base + spec->offset;
  }
  uintptr_t code = target;
#if defined(__arm__)
  code &= ~uintptr_t{1};
#endif
  const size_t size = std::max(size_t{1}, spec->expected_size);
  bool executable = false;
  for (const auto &h : module.headers)
    if (h.p_type == PT_LOAD && (h.p_flags & PF_X) && h.p_vaddr <= UINTPTR_MAX - module.base) {
      const auto start = module.base + h.p_vaddr;
      if (code >= start && code - start <= h.p_memsz && size <= h.p_memsz - (code - start))
        executable = true;
    }
  if (!target || !executable || !module.Contains(code, size))
    return DobbyFailure(DOBBY_ERROR_NOT_FOUND);
  if (spec->expected_size && memcmp(reinterpret_cast<void *>(code), spec->expected_bytes, spec->expected_size))
    return DobbyFailure(DOBBY_ERROR_CONFLICT);
  *address = reinterpret_cast<void *>(target);
  DobbyRecordEvent(DOBBY_EVENT_RESOLVE, DOBBY_ERROR_NONE, *address, size, handle);
  return DobbySuccess();
}
PUBLIC int DobbyHookImportEx(const char *name, const char *symbol, void *replacement, const DobbyImportOptions *options,
                             DobbyImportHandle *handle) {
  if (DobbyInPatchCoordinator())
    return DobbyFailure(DOBBY_ERROR_BUSY);
  DobbySetError(DOBBY_ERROR_NONE);
  if (!symbol || !*symbol || !replacement || !handle)
    return DobbyFailure(DOBBY_ERROR_INVALID_ARGUMENT);
  *handle = 0;
  if (options && (options->struct_size < sizeof(*options) || options->api_version != DOBBY_API_VERSION ||
                  !options->flags || (options->flags & ~(DOBBY_IMPORT_PLT | DOBBY_IMPORT_GLOB_DAT)) ||
                  (options->symbol_version && !*options->symbol_version)))
    return DobbyFailure(DOBBY_ERROR_INVALID_ARGUMENT);
  auto module = Acquire(name);
  if (!module)
    return RS_FAILED;
  HookOperationGuard guard;
  Import entry{module, replacement, {}};
  if (!Slots(*module, symbol, options ? options->symbol_version : nullptr, options ? options->flags : DOBBY_IMPORT_PLT,
             entry.slots))
    return DobbyFailure(DOBBY_ERROR_UNSUPPORTED_FORMAT);
  if (entry.slots.empty())
    return DobbyFailure(DOBBY_ERROR_NOT_FOUND);
  for (const auto &slot : entry.slots) {
    if (!slot.original || slot.original != entry.slots.front().original || slot.original == replacement)
      return DobbyFailure(DOBBY_ERROR_CONFLICT);
    for (const auto &[id, active] : Imports())
      for (const auto &other : active.slots)
        if (other.address == slot.address)
          return DobbyFailure(DOBBY_ERROR_CONFLICT);
  }
  if (!next_import)
    return DobbyFailure(DOBBY_ERROR_BUSY);
  const uint64_t id = next_import++;
  auto [it, inserted] = Imports().emplace(id, std::move(entry));
  (void)inserted;
  DobbyError warning = DOBBY_ERROR_NONE;
  int warning_errno = 0;
  for (auto &slot : it->second.slots) {
    if (!Patch(slot, slot.original, replacement)) {
      const auto cause = DobbyGetLastError();
      const int system_error = DobbyGetLastSystemError();
      bool rollback = true;
      for (auto &previous : it->second.slots) {
        if (previous.applied) {
          if (Patch(previous, replacement, previous.original))
            previous.applied = false;
          else
            rollback = false;
        }
      }
      if (rollback)
        Imports().erase(it);
      else
        *handle = id; // retain ownership for a retry of DobbyDestroyImport
      return DobbyFailure(rollback ? cause : DOBBY_ERROR_ROLLBACK_FAILED, system_error);
    }
    slot.applied = true;
    if (DobbyGetLastError() != DOBBY_ERROR_NONE) {
      warning = DobbyGetLastError();
      warning_errno = DobbyGetLastSystemError();
    }
  }
  *handle = id;
  DobbySetError(warning, warning_errno);
  return RS_SUCCESS;
}
PUBLIC int DobbyGetImportOriginal(DobbyImportHandle handle, void **original) {
  DobbySetError(DOBBY_ERROR_NONE);
  HookOperationGuard guard;
  if (!original)
    return DobbyFailure(DOBBY_ERROR_INVALID_ARGUMENT);
  auto it = Imports().find(handle);
  if (it == Imports().end())
    return DobbyFailure(DOBBY_ERROR_NOT_FOUND);
  *original = it->second.slots.front().original;
  return DobbySuccess();
}
PUBLIC int DobbyDestroyImport(DobbyImportHandle handle) {
  if (DobbyInPatchCoordinator())
    return DobbyFailure(DOBBY_ERROR_BUSY);
  DobbySetError(DOBBY_ERROR_NONE);
  std::shared_ptr<Module> module;
  DobbyError warning = DOBBY_ERROR_NONE;
  int warning_errno = 0;
  {
    HookOperationGuard guard;
    auto it = Imports().find(handle);
    if (it == Imports().end())
      return DobbyFailure(DOBBY_ERROR_NOT_FOUND);
    for (auto &slot : it->second.slots) {
      if (!slot.applied)
        continue;
      if (!Patch(slot, it->second.replacement, slot.original))
        return RS_FAILED;
      slot.applied = false;
      if (DobbyGetLastError() != DOBBY_ERROR_NONE) {
        warning = DobbyGetLastError();
        warning_errno = DobbyGetLastSystemError();
      }
    }
    module = std::move(it->second.module);
    Imports().erase(it);
  }
  module.reset();
  DobbySetError(warning, warning_errno);
  return RS_SUCCESS;
}

PUBLIC int DobbyHookImport(const char *name, const char *symbol, void *replacement, DobbyImportHandle *handle) {
  return DobbyHookImportEx(name, symbol, replacement, nullptr, handle);
}
PUBLIC int DobbyInspectImport(const char *name, const char *symbol, const DobbyImportOptions *options,
                              DobbyImportSlotInfo *output, size_t capacity, size_t *count) {
  DobbySetError(DOBBY_ERROR_NONE);
  if (!symbol || !*symbol || !count || (!output && capacity) ||
      (options && (options->struct_size < sizeof(*options) || options->api_version != DOBBY_API_VERSION ||
                   !options->flags || (options->flags & ~(DOBBY_IMPORT_PLT | DOBBY_IMPORT_GLOB_DAT)) ||
                   (options->symbol_version && !*options->symbol_version))))
    return DobbyFailure(DOBBY_ERROR_INVALID_ARGUMENT);
  *count = 0;
  auto module = Acquire(name);
  if (!module)
    return RS_FAILED;
  HookOperationGuard guard;
  std::vector<Slot> slots;
  if (!Slots(*module, symbol, options ? options->symbol_version : nullptr, options ? options->flags : DOBBY_IMPORT_PLT,
             slots))
    return DobbyFailure(DOBBY_ERROR_UNSUPPORTED_FORMAT);
  *count = slots.size();
  if (slots.empty())
    return DobbyFailure(DOBBY_ERROR_NOT_FOUND);
  if (!output && !capacity)
    return DobbySuccess();
  if (capacity < slots.size())
    return DobbyFailure(DOBBY_ERROR_PATCH_LIMIT);
  for (size_t i = 0; i < slots.size(); ++i) {
    const auto &slot = slots[i];
    output[i] = {slot.address, slot.original, nullptr, 0, slot.type, slot.version, 0};
    for (const auto &[id, entry] : Imports())
      for (const auto &owned : entry.slots)
        if (owned.address == slot.address) {
          output[i].owner = id;
          output[i].original = owned.original;
          output[i].conflict = owned.applied && slot.original != entry.replacement;
        }
  }
  return DobbySuccess();
}

void DobbyGetModulePluginState(size_t &module_count, size_t &import_count) {
  module_count = Modules().size();
  import_count = Imports().size();
}
