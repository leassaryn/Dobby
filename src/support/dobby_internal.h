#ifndef DOBBY_INTERNAL_H
#define DOBBY_INTERNAL_H

#include "dobby.h"
#include "core/dobby_error.h"

#include "logging/logging.h"
#include "logging/check_logging.h"

#include "xnucxx/LiteMemOpt.h"
#include "xnucxx/LiteMutableArray.h"
#include "xnucxx/LiteMutableBuffer.h"
#include "xnucxx/LiteIterator.h"

#include "platform/android/UnifiedInterface/platform.h"

#include "memory/platform_interface/std_memory.h"
#include "memory/platform_interface/ExecMemory/code_patch_tool.h"
#include "memory/platform_interface/ExecMemory/clear_cache_tool.h"

#include "memory/memory_arena.h"
#include "memory/assembly_code_builder.h"

#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>

bool DobbyInPatchCoordinator();
bool DobbyCoordinatorUsesRange(uintptr_t start, size_t size);

typedef struct _AssemblyCodeChunkBuffer {
  AssemblyCodeChunk chunk;
  uint8_t chunk_buffer[64];
} AssemblyCodeChunkBuffer;

typedef enum { kFunctionWrapper, kFunctionInlineHook, kDynamicBinaryInstrument } HookEntryType;

typedef struct HookEntry {
  int id;
  int type;

  union {
    void *target_address;
    void *function_address;
    void *instruction_address;
  };

  void *route;
  void *patch_address;
  bool needs_bti_prefix;
  int near_policy; // -1: legacy global policy
  size_t max_patch_bytes;

  // fixed-instructions which we relocated(patched)
  union {
    void *relocated_origin_instructions;
    void *relocated_origin_function;
  };

  bool is_committed;
  HookEntry *retired_next;

  AssemblyCodeChunkBuffer origin_chunk_;
} HookEntry;

#endif