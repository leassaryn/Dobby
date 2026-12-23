#include "dobby.h"
#include "plugins/bionic_linker_restriction/bionic_linker_restriction.h"

#include <cstdio>

namespace {
int callback_calls = 0;

int CountCallback(soinfo_t) {
  ++callback_calls;
  return 0;
}
} // namespace

int main() {
  // Disabling without an active bypass is a no-op.
  if (DobbySetLinkerNamespaceBypass(0) != RS_SUCCESS)
    return 1;

  // The legacy soinfo iteration fails closed and never invokes its callback.
  linker_iterate_soinfo(CountCallback);
  if (callback_calls != 0 || DobbyGetLastError() != DOBBY_ERROR_UNSUPPORTED_FORMAT)
    return 2;
  linker_iterate_soinfo(nullptr);
  if (DobbyGetLastError() != DOBBY_ERROR_INVALID_ARGUMENT)
    return 3;

  // Null handles are rejected instead of dereferenced.
  if (linker_soinfo_get_realpath(nullptr) != nullptr || DobbyGetLastError() != DOBBY_ERROR_INVALID_ARGUMENT)
    return 4;
  if (linker_soinfo_to_handle(nullptr) != 0 || DobbyGetLastError() != DOBBY_ERROR_INVALID_ARGUMENT)
    return 5;

  // Enabling is best-effort: it either installs and can be disabled again, or
  // reports a real error. A failure must never look like success.
  if (DobbySetLinkerNamespaceBypass(1) == RS_SUCCESS) {
    if (DobbySetLinkerNamespaceBypass(0) != RS_SUCCESS)
      return 6;
  } else if (DobbyGetLastError() == DOBBY_ERROR_NONE) {
    return 7;
  }

  std::printf("linker restriction: all checks passed\n");
  return 0;
}