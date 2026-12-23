#ifndef UNIFIED_INTERFACE_STD_MEMORY_H
#define UNIFIED_INTERFACE_STD_MEMORY_H

#include "support/common_header.h"

enum MemoryPermission { kNoAccess, kRead, kReadWrite, kReadWriteExecute, kReadExecute };

typedef struct _MemoryRange {
  void *address;
  size_t length;
} MemoryRange;

typedef struct _MemoryRegion {
  void *address;
  size_t length;
  MemoryPermission permission;
} MemoryRegion;

typedef MemoryRegion MemoryPage;

// A borrowed range of code or writable data inside an executable arena.
struct MemoryChunk : MemoryRange {
  inline void init_region_range(addr_t address, size_t size) {
    this->address = (void *)address;
    this->length = size;
  }

  inline void re_init_region_range(addr_t address, int size) {
    init_region_range(address, size);
  }

  inline void re_init_region_range(MemoryChunk *chunk) {
    init_region_range((addr_t)chunk->address, chunk->length);
  }

  inline addr_t raw_instruction_start() {
    return (addr_t)address;
  };

  inline size_t raw_instruction_size() {
    return length;
  };
};

typedef MemoryChunk AssemblyCodeChunk, WritableDataChunk;

#endif
