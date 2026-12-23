#include "backend/routing/Routing/DynamicBinaryInstrument/dynamic_binary_instrument.h"

#include "support/dobby_internal.h"

#include "backend/trampoline/ClosureTrampolineBridge/assembly_closure_trampoline.h"

#include "backend/routing/Routing/DynamicBinaryInstrument/intercept_routing_handler.h"

void DynamicBinaryInstrumentRouting::DispatchRouting() {
  BuildDynamicBinaryInstrumentRouting();

  // guard against a failed trampoline generation (e.g. no near code cave)
  if (trampoline_buffer_ == NULL || trampoline_buffer_->getSize() == 0) {
    ERROR_LOG("failed to generate trampoline buffer for %p", entry_->instruction_address);
    return;
  }

  // generate relocated code which size == trampoline size
  GenerateRelocatedCode(trampoline_buffer_->getSize());
}

// Add dbi_call handler before running the origin instructions
void DynamicBinaryInstrumentRouting::BuildDynamicBinaryInstrumentRouting() {
  // create closure trampoline jump to prologue_routing_dispath with the `entry_` data
  ClosureTrampolineEntry *closure_trampoline;

  void *handler = (void *)instrument_routing_dispatch;
#if __APPLE__
#if __has_feature(ptrauth_calls)
  handler = __builtin_ptrauth_strip(handler, ptrauth_key_asia);
#endif
#endif

  closure_trampoline = ClosureTrampoline::CreateClosureTrampoline(entry_, handler);
  closure_trampoline_ = closure_trampoline;
  if (!closure_trampoline)
    return;
  this->SetTrampolineTarget(closure_trampoline->address);
  DLOG(0, "[closure bridge] Carry data %p ", entry_);
  DLOG(0, "[closure bridge] Create prologue_dispatch_bridge %p", closure_trampoline->address);

  // generate trampoline buffer, run before `GenerateRelocatedCode`
  GenerateTrampolineBuffer(entry_->patch_address, GetTrampolineTarget());
}

#if 0
void *DynamicBinaryInstrumentRouting::GetTrampolineTarget() {
  return this->prologue_dispatch_bridge;
}
#endif
void DynamicBinaryInstrumentRouting::Destroy() {
  delete closure_trampoline_;
  closure_trampoline_ = nullptr;
  InterceptRouting::Destroy();
}
