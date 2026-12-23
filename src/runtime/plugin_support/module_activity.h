#ifndef DOBBY_RUNTIME_PLUGIN_SUPPORT_MODULE_ACTIVITY_H
#define DOBBY_RUNTIME_PLUGIN_SUPPORT_MODULE_ACTIVITY_H

#include <cstddef>
#include <cstdint>

namespace dobby {

// Answers whether code in [start, start + size) is still reachable from a
// component outside the module registry, for example a registered linker-load
// callback or a pending deferred hook. The runtime asks this before releasing a
// module, so it never links against an optional plugin directly: each component
// registers its own predicate at load time.
using ModuleRangePredicate = bool (*)(uintptr_t start, size_t size);

// Registration happens during static initialization, before any module can be
// acquired. Null predicates are ignored and duplicates are harmless.
void RegisterModuleRangePredicate(ModuleRangePredicate predicate);

// True when any registered predicate reports use of the range. Predicates run
// outside the registry lock, so they may take their own locks.
bool ModuleRangeInUse(uintptr_t start, size_t size);

} // namespace dobby

#endif