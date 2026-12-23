
#include "logging/logging.h"
#include "dobby.h"

#include "backend/trampoline/closure_bridge/common_bridge_handler.h"
#include "core/hook_types.h"

PUBLIC void intercept_routing_common_bridge_handler(RegisterContext *ctx, ClosureTrampolineEntry *entry) {
  DLOG(0, "Catch common bridge handler, carry data: %p, carry handler: %p", (HookEntry *)entry->carry_data,
       entry->carry_handler);

  typedef void (*intercept_routing_handler_t)(RegisterContext *ctx, ClosureTrampolineEntry *entry);
  intercept_routing_handler_t routing_handler = (intercept_routing_handler_t)entry->carry_handler;

  routing_handler(ctx, entry);
  return;
}
