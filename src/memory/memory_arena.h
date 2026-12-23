#ifndef MemoryAllocator_MemoryArena_h
#define MemoryAllocator_MemoryArena_h

#include "xnucxx/LiteMutableArray.h"

#include "support/memory_types.h"

#include <pthread.h>

typedef struct {
  MemoryChunk page;
  addr_t page_cursor;
  MemoryPermission permission;

} PageChunk;

class MemoryArena {
public:
  static MemoryChunk *AllocateChunk(int alloc_size, MemoryPermission permission);

  static WritableDataChunk *AllocateDataChunk(int alloc_size);

  static AssemblyCodeChunk *AllocateCodeChunk(int alloc_size);

  static void Destroy(MemoryChunk *chunk);
  static size_t RetainedBytes();
  static bool ReleaseAll(size_t &released_bytes);

  // Serialize concurrent allocations on the shared page pool.
  static void Lock();

  static void Unlock();

public:
  static LiteMutableArray *page_chunks;

  static pthread_mutex_t lock_;
};

#endif
