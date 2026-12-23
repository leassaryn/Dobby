#include "runtime/linker_environment.h"

#include <sys/system_properties.h>
#include <unistd.h>

#include <cstdint>
#include <cstdlib>

namespace {

int ReadApiLevel() {
  char value[PROP_VALUE_MAX]{};
  if (__system_property_get("ro.build.version.sdk", value) <= 0)
    return 0;
  char *end = nullptr;
  const long api = std::strtol(value, &end, 10);
  if (!end || *end || api <= 0 || api > 10000)
    return 0;
  return static_cast<int>(api);
}

bool Exists(const char *path) {
  return path && access(path, F_OK) == 0;
}

LinkerEnvironment Detect() {
  LinkerEnvironment environment;
  environment.api_level = ReadApiLevel();
  environment.is_64_bit = sizeof(void *) == sizeof(uint64_t);
#if defined(__LP64__)
  constexpr const char *apex = "/apex/com.android.runtime/bin/linker64";
  constexpr const char *system = "/system/bin/linker64";
#else
  constexpr const char *apex = "/apex/com.android.runtime/bin/linker";
  constexpr const char *system = "/system/bin/linker";
#endif
  // From Android 10 the linker lives in the runtime APEX. Prefer it when the
  // platform is new enough and the file is actually there, and keep the
  // /system path as the fallback for unusual images.
  if (environment.api_level >= 29 && Exists(apex))
    environment.path = apex;
  else if (Exists(system))
    environment.path = system;
  else if (Exists(apex))
    environment.path = apex;
  environment.under_apex = environment.path == apex;
  return environment;
}

} // namespace

const LinkerEnvironment &GetLinkerEnvironment() {
  static const LinkerEnvironment environment = Detect();
  return environment;
}