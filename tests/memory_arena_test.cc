#include "dobby.h"
#include "memory/exec_memory/code_patch_tool.h"
#include "memory/memory_arena.h"
#include "memory/near_memory_arena.h"

#include <cstdio>
#include <cstring>

namespace {
int failures = 0;
#define EXPECT(x)                                                                                                      \
  do {                                                                                                                 \
    if (!(x)) {                                                                                                        \
      ++failures;                                                                                                      \
      std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x);                                                             \
    }                                                                                                                  \
  } while (0)

constexpr size_t kNearRange = 256 * 1024 * 1024;
} // namespace

int main() {
  const addr_t anchor = reinterpret_cast<addr_t>(&main) & ~addr_t{1};

  // A near allocation must land inside the requested branch range.
  AssemblyCodeChunk *near_chunk = NearMemoryArena::AllocateCodeChunk(anchor, kNearRange, 64);
  EXPECT(near_chunk != nullptr);
  if (!near_chunk)
    return 1;
  const addr_t near_address = reinterpret_cast<addr_t>(near_chunk->address);
  const addr_t distance = near_address > anchor ? near_address - anchor : anchor - near_address;
  EXPECT(distance < kNearRange);

  // Allocated code is writable through the patch path and reads back.
  uint8_t pattern[8] = {0x1f, 0x20, 0x03, 0xd5, 0xef, 0xbe, 0xad, 0xde};
  EXPECT(CodePatch(near_chunk->address, pattern, sizeof(pattern)) == kMemoryOperationSuccess);
  EXPECT(std::memcmp(near_chunk->address, pattern, sizeof(pattern)) == 0);

  // The near and ordinary pools are separate pages.
  AssemblyCodeChunk *far_chunk = MemoryArena::AllocateCodeChunk(64);
  EXPECT(far_chunk != nullptr);
  EXPECT(far_chunk && far_chunk->address != near_chunk->address);

  DobbyResourceStats stats{};
  stats.struct_size = sizeof(stats);
  EXPECT(DobbyGetResourceStats(&stats) == RS_SUCCESS);
  EXPECT(stats.retained_code_bytes > 0);

  size_t released = 0;
  EXPECT(DobbyReleaseCodeMemory(&released) == RS_SUCCESS);
  EXPECT(released > 0);
  stats = {};
  stats.struct_size = sizeof(stats);
  EXPECT(DobbyGetResourceStats(&stats) == RS_SUCCESS);
  EXPECT(stats.retained_code_bytes == 0);

  // The pools recover after an explicit release.
  AssemblyCodeChunk *again = MemoryArena::AllocateCodeChunk(32);
  EXPECT(again != nullptr);
  released = 0;
  EXPECT(DobbyReleaseCodeMemory(&released) == RS_SUCCESS);

  if (failures) {
    std::fprintf(stderr, "%d checks failed\n", failures);
    return 1;
  }
  std::printf("memory arena: all checks passed\n");
  return 0;
}