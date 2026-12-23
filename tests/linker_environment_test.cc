#include "runtime/linker_environment.h"
#include "runtime/plugin_support/elf_symbols.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {
bool ReadFile(const char *path, std::vector<uint8_t> &bytes) {
  const int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return false;
  struct Close {
    int fd;
    ~Close() {
      close(fd);
    }
  } close_fd{fd};
  struct stat status{};
  if (fstat(fd, &status) || status.st_size <= 0 || uint64_t(status.st_size) > 256 * 1024 * 1024)
    return false;
  bytes.resize(static_cast<size_t>(status.st_size));
  size_t cursor = 0;
  while (cursor < bytes.size()) {
    const auto length = read(fd, bytes.data() + cursor, bytes.size() - cursor);
    if (length < 0 && errno == EINTR)
      continue;
    if (length <= 0)
      return false;
    cursor += static_cast<size_t>(length);
  }
  return true;
}
} // namespace

int main() {
  const LinkerEnvironment &environment = GetLinkerEnvironment();
  if (&environment != &GetLinkerEnvironment())
    return 1; // the detected environment is cached
  if (environment.api_level < 21) {
    std::fprintf(stderr, "unexpected API level %d\n", environment.api_level);
    return 2;
  }
  if (!environment.path || access(environment.path, F_OK) != 0) {
    std::fprintf(stderr, "linker path unavailable: %s\n", environment.path ? environment.path : "(null)");
    return 3;
  }
  if (environment.under_apex != (std::strncmp(environment.path, "/apex/", 6) == 0)) {
    std::fprintf(stderr, "inconsistent APEX flag for %s\n", environment.path);
    return 4;
  }
  if (environment.is_64_bit != (sizeof(void *) == 8))
    return 5;

  // The detected file must be the linker image: it has to carry the loader
  // entry points the integration resolves. Private soinfo symbols are
  // version-dependent and are checked individually at their call sites.
  std::vector<uint8_t> bytes;
  if (!ReadFile(environment.path, bytes))
    return 6;
  for (const char *name : {"__loader_dlopen", "__loader_dlsym"}) {
    if (!dobby::FindFileSymbol(bytes, name)) {
      std::fprintf(stderr, "%s missing from %s\n", name, environment.path);
      return 7;
    }
  }
  std::printf("linker environment: %s (API %d)\n", environment.path, environment.api_level);
  return 0;
}