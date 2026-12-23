#include "runtime/plugin_support/module_activity.h"

#include <mutex>
#include <vector>

namespace dobby {
namespace {

std::mutex &RegistryMutex() {
  static std::mutex value;
  return value;
}

std::vector<ModuleRangePredicate> &Predicates() {
  static std::vector<ModuleRangePredicate> value;
  return value;
}

} // namespace

void RegisterModuleRangePredicate(ModuleRangePredicate predicate) {
  if (!predicate)
    return;
  std::lock_guard<std::mutex> lock(RegistryMutex());
  Predicates().push_back(predicate);
}

bool ModuleRangeInUse(uintptr_t start, size_t size) {
  std::vector<ModuleRangePredicate> snapshot;
  {
    std::lock_guard<std::mutex> lock(RegistryMutex());
    snapshot = Predicates();
  }
  for (const auto predicate : snapshot) {
    if (predicate(start, size))
      return true;
  }
  return false;
}

} // namespace dobby