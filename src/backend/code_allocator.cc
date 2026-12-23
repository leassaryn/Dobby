#include "backend/code_allocator.h"

#include "memory/memory_arena.h"
#include "memory/near_memory_arena.h"
#include "memory/platform_interface/ExecMemory/code_patch_tool.h"

MemoryCodeAllocator &MemoryCodeAllocator::Shared() {
  static MemoryCodeAllocator allocator;
  return allocator;
}

AssemblyCodeChunk *MemoryCodeAllocator::Allocate(uintptr_t position, size_t range, size_t size) {
#ifdef DOBBY_HAS_NEAR_BRANCH
  if (range) {
    if (auto *chunk = NearMemoryArena::AllocateCodeChunk(position, range, static_cast<int>(size)))
      return chunk;
  }
#else
  (void)position;
  (void)range;
#endif
  return MemoryArena::AllocateCodeChunk(static_cast<int>(size));
}

bool MemoryCodeAllocator::Write(AssemblyCodeChunk *chunk, const void *data, size_t size) {
  auto *bytes = static_cast<uint8_t *>(const_cast<void *>(data));
  return CodePatch(chunk->address, bytes, static_cast<uint32_t>(size)) == kMemoryOperationSuccess;
}