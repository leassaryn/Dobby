#ifndef DYNAMIC_BINARY_INSTRUMENT_H
#define DYNAMIC_BINARY_INSTRUMENT_H

#include <memory>

#include "support/dobby_internal.h"
#include "core/hook_types.h"

#include "core/interceptor.h"

#include "backend/routing/intercept_routing.h"

#include "backend/trampoline/closure_bridge/assembly_closure_trampoline.h"

#define X64InterceptRouting InterceptRouting
#define ARM64InterceptRouting InterceptRouting

class DynamicBinaryInstrumentRouting : public X64InterceptRouting {
public:
  DynamicBinaryInstrumentRouting(HookEntry *entry, void *handler) : X64InterceptRouting(entry) {
    this->handler = handler;
  }

  void DispatchRouting() override;
  void Destroy() override;
  void *GetUserReplacement() override {
    return handler;
  }

public:
  void *handler;

private:
  virtual void BuildDynamicBinaryInstrumentRouting();

private:
  std::unique_ptr<ClosureTrampolineEntry> closure_trampoline_;
};

#endif
