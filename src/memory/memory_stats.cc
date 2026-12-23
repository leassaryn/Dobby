#include "support/diagnostics.h"

#include "memory/memory_arena.h"
#ifdef DOBBY_HAS_NEAR_BRANCH
#include "memory/near_memory_arena.h"
#endif

size_t DobbyRetainedCodeBytes() {
  size_t bytes = MemoryArena::RetainedBytes();
#ifdef DOBBY_HAS_NEAR_BRANCH
  bytes += NearMemoryArena::RetainedBytes();
#endif
  return bytes;
}

bool DobbyReleaseAllCodeBytes(size_t &released_bytes) {
  bool success = MemoryArena::ReleaseAll(released_bytes);
#ifdef DOBBY_HAS_NEAR_BRANCH
  success = NearMemoryArena::ReleaseAll(released_bytes) && success;
#endif
  return success;
}