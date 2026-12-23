// Instruments imported libc functions and reports how often they run.
#include "dobby.h"

#include <cstdio>
#include <map>

namespace {
std::map<void *, const char *> *g_names = nullptr;
int g_calls = 0;

void OnCall(RegisterContext *, const HookEntryInfo *info) {
  if (g_names->find(info->function_address) != g_names->end())
    ++g_calls;
}
} // namespace

int main() {
  log_set_level(0);
  g_names = new std::map<void *, const char *>();
  for (const char *name : {"open", "open64"}) {
    void *address = DobbySymbolResolver(nullptr, name);
    if (!address) {
      std::printf("cannot resolve %s\n", name);
      continue;
    }
    if (g_names->find(address) != g_names->end())
      continue; // open and open64 may be aliases of the same entry point
    g_names->emplace(address, name);
    if (DobbyInstrument(address, OnCall) != RS_SUCCESS)
      std::printf("cannot instrument %s: %s\n", name, DobbyGetErrorMessage(DobbyGetLastError()));
  }

  if (FILE *file = std::fopen("/proc/self/stat", "r"))
    std::fclose(file);
  std::printf("open intercepted %d time(s)\n", g_calls);

  for (const auto &entry : *g_names)
    DobbyDestroy(entry.first);
  delete g_names;
  return 0;
}