#ifndef DOBBY_MEMORY_PAGE_CHUNK_H
#define DOBBY_MEMORY_PAGE_CHUNK_H

#include "support/memory_types.h"

// One owned executable page and the next free byte inside it.
struct PageChunk {
  MemoryChunk page;
  addr_t page_cursor;
  MemoryPermission permission;
};

#endif