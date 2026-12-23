#ifndef DOBBY_CORE_HOOK_TYPES_H
#define DOBBY_CORE_HOOK_TYPES_H

#include "core/hook_routing.h"
#include "support/memory_types.h"
#include "dobby.h"

#include <cstddef>
#include <cstdint>

// Patch coordination queries implemented by the hook lifecycle.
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

  HookRouting *route;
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