#include "support/platform_macro.h"
#include "dobby.h"
#if defined(TARGET_ARCH_ARM64)

#include "architecture/assembler/assembler_arm64.h"

#include "support/dobby_internal.h"

using namespace zz::arm64;

void set_routing_bridge_next_hop(RegisterContext *ctx, void *address) {
  *reinterpret_cast<void **>(&ctx->general.x[TMP_REG_0.code()]) = address;
}

void get_routing_bridge_next_hop(RegisterContext *ctx, void *address) {
}

#endif
