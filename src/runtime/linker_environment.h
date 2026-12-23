#ifndef DOBBY_RUNTIME_LINKER_ENVIRONMENT_H
#define DOBBY_RUNTIME_LINKER_ENVIRONMENT_H

// The Android dynamic linker is the only source of loader internals Dobby
// uses. Its location and the private symbol names inside it depend on the
// platform version, so the integration is described here once instead of being
// assumed at every call site.
struct LinkerEnvironment {
  int api_level = 0;
  bool is_64_bit = false;
  bool under_apex = false;
  // Existing linker file, or nullptr when it cannot be located.
  const char *path = nullptr;
};

// Cached for the process lifetime. Never returns nullptr.
const LinkerEnvironment &GetLinkerEnvironment();

#endif