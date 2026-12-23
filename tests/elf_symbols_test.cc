#include "runtime/elf_image.h"
#include "runtime/elf_symbols.h"

#include <dlfcn.h>
#include <link.h>

#include <cstdio>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>

namespace {
int failures = 0;
#define CHECK(x)                                                                                                       \
  do {                                                                                                                 \
    if (!(x)) {                                                                                                        \
      ++failures;                                                                                                      \
      std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x);                                                             \
    }                                                                                                                  \
  } while (0)

struct Search {
  const char *name;
  uintptr_t base = 0;
  const ElfW(Phdr) *headers = nullptr;
  size_t count = 0;
  bool found = false;
};

int Find(struct dl_phdr_info *info, size_t, void *context) {
  auto &search = *static_cast<Search *>(context);
  const char *path = info->dlpi_name;
  if (!path || !*path)
    return 0;
  const char *basename = std::strrchr(path, '/');
  basename = basename ? basename + 1 : path;
  if (std::strcmp(search.name, basename))
    return 0;
  search.base = info->dlpi_addr;
  search.headers = info->dlpi_phdr;
  search.count = info->dlpi_phnum;
  search.found = true;
  return 1;
}

// Loads a real Android library and returns the same view the runtime builds
// for a module: load bias plus program headers.
struct Library {
  void *handle = nullptr;
  ElfImage image;
};

Library Open(const char *name) {
  Library library;
  library.handle = dlopen(name, RTLD_NOW);
  CHECK(library.handle != nullptr);
  if (!library.handle)
    return library;
  Search search{name};
  dl_iterate_phdr(Find, &search);
  CHECK(search.found);
  if (search.found)
    library.image = ElfImage{search.base, std::span<const ElfW(Phdr)>(search.headers, search.count)};
  return library;
}

uintptr_t Normalize(uintptr_t address) {
#if defined(__arm__)
  // ARM function addresses may carry the Thumb bit.
  return address & ~uintptr_t{1};
#else
  return address;
#endif
}

void TestLibc() {
  Library libc = Open("libc.so");
  if (!libc.handle)
    return;
  for (const char *name : {"malloc", "free", "open", "close"}) {
    const void *resolved = dlsym(libc.handle, name);
    CHECK(resolved != nullptr);
    const auto symbol = ElfFindDynamicSymbol(libc.image, name);
    CHECK(symbol.has_value());
    if (symbol && resolved)
      CHECK(Normalize(symbol->address) == Normalize(reinterpret_cast<uintptr_t>(resolved)));
    if (symbol)
      CHECK(symbol->type == STT_FUNC);
  }
  CHECK(!ElfFindDynamicSymbol(libc.image, "dobby_no_such_symbol"));
  CHECK(!ElfFindDynamicSymbol(libc.image, ""));

  // Bionic versions its exports; the default version of a public libc
  // symbol is LIBC.
  const auto versioned = ElfFindDynamicSymbol(libc.image, "malloc", "LIBC");
  CHECK(versioned.has_value());
  if (versioned)
    CHECK(versioned->address == ElfFindDynamicSymbol(libc.image, "malloc")->address);
  CHECK(!ElfFindDynamicSymbol(libc.image, "malloc", "DOBBY_NO_SUCH_VERSION"));
  CHECK(!ElfFindDynamicSymbol(libc.image, "dobby_no_such_symbol", "LIBC"));
  dlclose(libc.handle);
}

void TestLibm() {
  Library libm = Open("libm.so");
  if (!libm.handle)
    return;
  const void *resolved = dlsym(libm.handle, "sin");
  CHECK(resolved != nullptr);
  const auto symbol = ElfFindDynamicSymbol(libm.image, "sin");
  CHECK(symbol.has_value());
  if (symbol && resolved)
    CHECK(Normalize(symbol->address) == Normalize(reinterpret_cast<uintptr_t>(resolved)));
  dlclose(libm.handle);
}
} // namespace

int main() {
  TestLibc();
  TestLibm();
  if (failures) {
    std::fprintf(stderr, "%d checks failed\n", failures);
    return 1;
  }
  std::printf("elf symbols: all checks passed\n");
  return 0;
}