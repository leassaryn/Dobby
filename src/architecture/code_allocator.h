#pragma once

#include "support/memory_types.h"

#include <cstddef>
#include <cstdint>

// Executable-memory services the architecture needs while emitting code.
// Implemented outside architecture so ISA code never depends on an allocator
// or a platform.
class CodeAllocator {
public:
  virtual ~CodeAllocator() = default;

  // Allocate `size` executable bytes. When `range` is non-zero, prefer an
  // address near `position` within that range.
  virtual AssemblyCodeChunk *Allocate(uintptr_t position, size_t range, size_t size) = 0;

  // Copy relocated bytes into an allocated chunk, handling protection changes
  // and instruction-cache maintenance.
  virtual bool Write(AssemblyCodeChunk *chunk, const void *data, size_t size) = 0;
};