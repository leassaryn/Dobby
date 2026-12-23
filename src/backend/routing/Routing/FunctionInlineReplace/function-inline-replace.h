#ifndef FUNCTION_INLINE_REPLACE_H
#define FUNCTION_INLINE_REPLACE_H

#include "support/dobby_internal.h"

#include "backend/routing/InterceptRouting.h"
#include "core/Interceptor.h"

#include "backend/trampoline/ClosureTrampolineBridge/AssemblyClosureTrampoline.h"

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
