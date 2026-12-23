#include <memory>

#include "support/dobby_internal.h"
#include "dobby.h"
#include "support/diagnostics.h"
#include "core/hook_types.h"

#include "backend/routing/intercept_routing.h"
#include "backend/routing/dynamic_binary_instrument/dynamic_binary_instrument.h"

PUBLIC int DobbyInstrument(void *address, DBICallTy handler) {
  if (DobbyInPatchCoordinator())
    return DobbyFailure(DOBBY_ERROR_BUSY);
  HookOperationGuard operation;
  DobbySetError(DOBBY_ERROR_NONE);
  if (!address || !handler) {
    ERROR_LOG("null instruction address or handler");
    return DobbyFailure(DOBBY_ERROR_INVALID_ARGUMENT);
  }

#if defined(TARGET_ARCH_ARM64)
  if ((reinterpret_cast<uintptr_t>(address) & 3) != 0)
    return DobbyFailure(DOBBY_ERROR_INVALID_ARGUMENT);
#endif

  RAW_LOG(1, "\n\n");
  DLOG(0, "[DobbyInstrument] Initialize at %p", address);

  // check if we already instrument
  HookEntry *entry = Interceptor::SharedInstance()->FindHookEntry(address);
  if (entry) {
    // reject conflicts: this address is already hooked with a different mechanism
    if (entry->type != kDynamicBinaryInstrument) {
      ERROR_LOG("address %p is already hooked; destroy it before instrumenting", address);
      return DobbyFailure(DOBBY_ERROR_CONFLICT);
    }
    DynamicBinaryInstrumentRouting *route = (DynamicBinaryInstrumentRouting *)entry->route;
    if (route->handler == reinterpret_cast<void *>(handler)) {
      // idempotent: already instrumented with the same handler; succeed as a no-op
      return DobbySuccess();
    }
    ERROR_LOG("address %p already has a different handler; destroy it before instrumenting", address);
    return DobbyFailure(DOBBY_ERROR_CONFLICT);
  }

  auto prepared_entry = std::make_unique<HookEntry>();
  prepared_entry->id = Interceptor::SharedInstance()->GetHookEntryCount();
  prepared_entry->type = kDynamicBinaryInstrument;
  prepared_entry->near_policy = -1;
  prepared_entry->instruction_address = address;

  auto route = std::make_unique<DynamicBinaryInstrumentRouting>(prepared_entry.get(), (void *)handler);
  route->Prepare();
  route->DispatchRouting();

  // abort if relocation/trampoline generation failed
  if (!route->IsReady()) {
    ERROR_LOG("failed to prepare instrument for %p", address);
    route->Destroy();
    if (DobbyGetLastError() == DOBBY_ERROR_NONE)
      DobbySetError(DOBBY_ERROR_RELOCATION_FAILED);
    return RS_FAILED;
  }

  if (!route->Commit()) {
    route->Destroy();
    if (DobbyGetLastError() == DOBBY_ERROR_NONE)
      DobbySetError(DOBBY_ERROR_RELOCATION_FAILED);
    return RS_FAILED;
  }
  HookEntry *committed = prepared_entry.release();
  route.release();
  Interceptor::SharedInstance()->AddHookEntry(committed);

  return RS_SUCCESS;
}
