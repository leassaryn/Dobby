#pragma once

#include "architecture/code_allocator.h"

// Backend implementation of the architecture's executable-memory contract.
// It is the only place that knows about arenas, protection and cache
// maintenance for emitted code.
class MemoryCodeAllocator : public CodeAllocator {
public:
  static MemoryCodeAllocator &Shared();

  AssemblyCodeChunk *Allocate(uintptr_t position, size_t range, size_t size) override;
  bool Write(AssemblyCodeChunk *chunk, const void *data, size_t size) override;

private:
  MemoryCodeAllocator() = default;
};