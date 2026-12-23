#include "support/dobby_internal.h"
#include "support/diagnostics.h"
#include "core/interceptor.h"
#include "core/hook_lifecycle.h"
#include "runtime/plugin_support/packed_relocations.h"
#include "runtime/elf_image.h"
#include "runtime/elf_symbols.h"
#include <dlfcn.h>
#include <link.h>
#include <elf.h>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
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
  ElfImage View() const {
    return ElfImage{base, std::span<const ElfW(Phdr)>(headers)};
  }
  bool Contains(uintptr_t address, size_t length) const {
    return View().Contains(address, length);
  }
  uintptr_t Pointer(uintptr_t offset, size_t length) const {
    return View().Pointer(offset, length);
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

uint64_t next_module = 1, next_import = 1;

std::string_view Version(const DobbyImportOptions *options) {
  return options && options->symbol_version ? std::string_view(options->symbol_version) : std::string_view{};
}

bool Slots(const Module &module, std::string_view name, std::string_view version, uint32_t flags,
           std::vector<Slot> &slots) {
  std::vector<ElfImportSlot> found;
  if (!ElfFindImportSlots(module.View(), name, version, flags, found))
    return false;
  for (const auto &slot : found)
    slots.push_back({slot.address, slot.original, false, slot.type, slot.version});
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
std::optional<std::vector<uint8_t>> BuildId(const Module &module) {
  return ElfReadBuildId(module.View());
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
  const auto id = BuildId(*it->second);
  if (!id)
    return DobbyFailure(DOBBY_ERROR_NOT_FOUND);
  *size = id->size();
  if (!bytes && !capacity)
    return DobbySuccess();
  if (capacity < id->size())
    return DobbyFailure(DOBBY_ERROR_PATCH_LIMIT);
  memcpy(bytes, id->data(), id->size());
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
    const auto id = BuildId(module);
    if (!id || id->size() != spec->build_id_size || memcmp(id->data(), spec->build_id, id->size()))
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
  if (!Slots(*module, symbol, Version(options), options ? options->flags : DOBBY_IMPORT_PLT, entry.slots))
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
  if (!Slots(*module, symbol, Version(options), options ? options->flags : DOBBY_IMPORT_PLT, slots))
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
