#ifndef FUNCTION_INLINE_REPLACE_H
#define FUNCTION_INLINE_REPLACE_H

#include "support/dobby_internal.h"
#include "core/hook_types.h"

#include "backend/routing/intercept_routing.h"
#include "core/interceptor.h"

#include "backend/trampoline/ClosureTrampolineBridge/assembly_closure_trampoline.h"

class FunctionInlineReplaceRouting : public InterceptRouting {
public:
  FunctionInlineReplaceRouting(HookEntry *entry, void *replace_call) : InterceptRouting(entry) {
    this->replace_call = replace_call;
  }

  void DispatchRouting() override;

private:
  virtual void BuildReplaceRouting();

private:
  void *replace_call;
};

#endif
