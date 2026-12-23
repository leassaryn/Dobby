#include "architecture/assembly_code_builder.h"
#include "dobby.h"
#include "support/diagnostics.h"

#include "support/dobby_internal.h"

AssemblyCodeChunk *AssemblyCodeBuilder::FinalizeFromAddress(addr_t address, int size) {
  AssemblyCodeChunk *result = nullptr;
  result = new AssemblyCodeChunk;
  result->init_region_range(address, size);
  return result;
}

AssemblyCodeChunk *AssemblyCodeBuilder::FinalizeFromTurboAssembler(AssemblerBase *assembler, CodeAllocator *allocator) {
  if (!assembler->valid()) {
    DobbySetError(DOBBY_ERROR_INVALID_ENCODING);
    return nullptr;
  }
  AssemblyCodeChunk *result = nullptr;

  CodeBufferBase *buffer = nullptr;
  buffer = (CodeBufferBase *)assembler->GetCodeBuffer();

  void *realized_address = assembler->GetRealizedAddress();
  if (realized_address == nullptr) {
    int buffer_size = 0;
    {
      buffer_size = buffer->getSize();
#if defined(TARGET_ARCH_ARM64) || defined(TARGET_ARCH_ARM)
      // FIXME: need it ? actually ???
      // extra bytes for align needed
      buffer_size += 4;
#endif
    }

    // assembler without specific memory address
    result = allocator->Allocate(0, 0, buffer_size);
    if (result == nullptr)
      return nullptr;

    realized_address = (void *)result->raw_instruction_start();
    assembler->SetRealizedAddress(realized_address);
  } else {
    result = AssemblyCodeBuilder::FinalizeFromAddress((addr_t)realized_address, buffer->getSize());
  }

  // Realize(Relocate) the buffer_code to the executable_memory_address, remove the ExternalLabels, etc, the pc-relative
  // instructions
  if (!allocator->Write(result, buffer->getRawBuffer(), buffer->getSize())) {
    delete result;
    return nullptr;
  }

  return result;
}