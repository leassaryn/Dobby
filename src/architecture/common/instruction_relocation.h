#include "architecture/code_allocator.h"
#include "support/dobby_internal.h"

void GenRelocateCodeAndBranch(void *buffer, AssemblyCodeChunk *origin, AssemblyCodeChunk *relocated,
                              CodeAllocator *allocator);
