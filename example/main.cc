#include "dobby.h"

#include <cstdio>

namespace {
int (*g_original_add)(int, int) = nullptr;

int ReplaceAdd(int a, int b) {
  std::printf("add(%d, %d) intercepted\n", a, b);
  return g_original_add ? g_original_add(a, b) : 0;
}

__attribute__((noinline)) int Add(int a, int b) {
  return a + b;
}
} // namespace

int main() {
  std::printf("Dobby %s\n", DobbyBuildVersion());
  void *target = reinterpret_cast<void *>(&Add);
  if (DobbyHook(target, reinterpret_cast<void *>(&ReplaceAdd), reinterpret_cast<void **>(&g_original_add)) !=
      RS_SUCCESS) {
    std::printf("DobbyHook failed: %s\n", DobbyGetErrorMessage(DobbyGetLastError()));
    return 1;
  }
  std::printf("Add(2, 3) = %d\n", Add(2, 3));
  DobbyDestroy(target);
  std::printf("after destroy Add(2, 3) = %d\n", Add(2, 3));
  return 0;
}