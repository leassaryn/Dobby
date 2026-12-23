#include "dobby.h"
#include "support/common_header.h"
#include "core/interceptor.h"
#include "support/diagnostics.h"
#include "core/hook_lifecycle.h"
#include "runtime/plugin_support/module_activity.h"

#include <dlfcn.h>

#include <vector>
#include <mutex>
#include <algorithm>
#include <atomic>
#include <memory>
#include <cerrno>
#include "core/hook_types.h"

namespace {
std::mutex callback_mutex;
struct Callback {
  DobbyCallbackHandle id;
  linker_load_callback_t function;
  size_t active = 0;
  bool enabled = true;
};
auto &Callbacks() {
  static std::vector<std::shared_ptr<Callback>> values;
  return values;
}
uint64_t next_callback = 1;
std::atomic<size_t> active_loads{0};
struct LoadScope {
  InstrumentCallbackScope retention;
  LoadScope() {
    ++active_loads;
  }
  ~LoadScope() {
    --active_loads;
  }
};
void *loader_target = nullptr;
#if defined(__ANDROID__)
using Loader = void *(*)(const char *, int, const void *);
#else
using Loader = void *(*)(const char *, int);
#endif
std::atomic<Loader> original_loader{nullptr};

void Notify(const char *filename, void *result) {
  if (!result || !filename || dobby_internal_loader_depth)
    return;
  std::vector<std::shared_ptr<Callback>> snapshot;
  {
    std::lock_guard<std::mutex> lock(callback_mutex);
    snapshot = Callbacks();
  }
  for (auto &callback : snapshot) {
    {
      std::lock_guard<std::mutex> lock(callback_mutex);
      if (!callback->enabled)
        continue;
      ++callback->active;
    }
    callback->function(filename, result);
    std::lock_guard<std::mutex> lock(callback_mutex);
    --callback->active;
  }
}

#if defined(__ANDROID__)
void *Load(const char *filename, int flags, const void *caller) {
  LoadScope scope;
  void *result = original_loader.load()(filename, flags, caller);
#else
void *Load(const char *filename, int flags) {
  LoadScope scope;
  void *result = original_loader.load()(filename, flags);
#endif
  const auto error = DobbyGetLastError();
  const int system_error = DobbyGetLastSystemError(), saved_errno = errno;
  Notify(filename, result);
  DobbySetError(error, system_error);
  errno = saved_errno;
  return result;
}
} // namespace

PUBLIC int DobbyRegisterImageLoadCallback(linker_load_callback_t callback, DobbyCallbackHandle *handle) {
  if (DobbyInPatchCoordinator())
    return DobbyFailure(DOBBY_ERROR_BUSY);
  DobbySetError(DOBBY_ERROR_NONE);
  if (!callback || !handle)
    return DobbyFailure(DOBBY_ERROR_INVALID_ARGUMENT);
  *handle = 0;
  // Resolve before taking the operation lock: loader constructors may call Dobby.
#if defined(__ANDROID__)
  void *resolved = DobbySymbolResolver(nullptr, "__loader_dlopen");
#else
  void *resolved = DobbySymbolResolver(nullptr, "dlopen");
#endif
  HookOperationGuard operation;
  if (!loader_target)
    loader_target = resolved;
  if (!loader_target)
    return DobbyFailure(DOBBY_ERROR_NOT_FOUND);
  void *original = nullptr;
  if (DobbyPrepare(loader_target, reinterpret_cast<void *>(Load), &original) != RS_SUCCESS)
    return RS_FAILED;
  original_loader = reinterpret_cast<Loader>(original);
  if (DobbyCommit(loader_target) != RS_SUCCESS)
    return RS_FAILED;
  std::lock_guard<std::mutex> lock(callback_mutex);
  for (const auto &existing : Callbacks()) {
    if (existing->function == callback) {
      *handle = existing->id;
      return DobbySuccess();
    }
  }
  if (!next_callback)
    return DobbyFailure(DOBBY_ERROR_BUSY);
  auto entry = std::make_shared<Callback>();
  entry->id = next_callback++;
  entry->function = callback;
  Callbacks().push_back(entry);
  *handle = entry->id;
  return DobbySuccess();
}
PUBLIC void dobby_register_image_load_callback(linker_load_callback_t callback) {
  DobbyCallbackHandle handle;
  DobbyRegisterImageLoadCallback(callback, &handle);
}
PUBLIC int DobbyUnregisterImageLoadCallback(DobbyCallbackHandle handle) {
  if (DobbyInPatchCoordinator())
    return DobbyFailure(DOBBY_ERROR_BUSY);
  DobbySetError(DOBBY_ERROR_NONE);
  std::lock_guard<std::mutex> lock(callback_mutex);
  auto it =
      std::find_if(Callbacks().begin(), Callbacks().end(), [&](const auto &entry) { return entry->id == handle; });
  if (it == Callbacks().end())
    return DobbyFailure(DOBBY_ERROR_NOT_FOUND);
  if ((*it)->active)
    return DobbyFailure(DOBBY_ERROR_BUSY);
  (*it)->enabled = false;
  Callbacks().erase(it);
  return DobbySuccess();
}
PUBLIC int DobbyStopImageLoadMonitor(void) {
  if (DobbyInPatchCoordinator())
    return DobbyFailure(DOBBY_ERROR_BUSY);
  DobbySetError(DOBBY_ERROR_NONE);
  HookOperationGuard operation;
  {
    std::lock_guard<std::mutex> lock(callback_mutex);
    if (!Callbacks().empty() || active_loads.load())
      return DobbyFailure(DOBBY_ERROR_BUSY);
  }
  if (!loader_target)
    return DobbySuccess();
  DobbyHookInfo info{};
  info.struct_size = sizeof(info);
  if (DobbyQueryHook(loader_target, &info) == RS_SUCCESS) {
    if (info.replacement != reinterpret_cast<void *>(Load))
      return DobbyFailure(DOBBY_ERROR_CONFLICT);
    if (DobbyDestroy(loader_target) != RS_SUCCESS)
      return RS_FAILED;
  }
  loader_target = nullptr;
  return DobbySuccess();
}

namespace {

bool CallbacksUseRange(uintptr_t start, size_t size) {
  std::lock_guard<std::mutex> lock(callback_mutex);
  for (const auto &entry : Callbacks()) {
    uintptr_t address = reinterpret_cast<uintptr_t>(entry->function) & ~uintptr_t{1};
    if (address >= start && address - start < size)
      return true;
  }
  return false;
}

// The runtime queries registered predicates before releasing a module, so it
// does not need to link against this optional plugin.
struct RangeRegistration {
  RangeRegistration() {
    dobby::RegisterModuleRangePredicate(CallbacksUseRange);
  }
} range_registration;

} // namespace

void DobbyGetImageMonitorState(size_t &count, int &active) {
  std::lock_guard<std::mutex> lock(callback_mutex);
  count = Callbacks().size();
  active = loader_target != nullptr;
}
