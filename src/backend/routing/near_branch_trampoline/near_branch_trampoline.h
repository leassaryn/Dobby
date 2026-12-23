#ifndef PLUGIN_NEAR_BRANCH_TRAMPOLINE_H
#define PLUGIN_NEAR_BRANCH_TRAMPOLINE_H

#include "support/dobby_internal.h"

#include "backend/routing/routing_plugin/routing_plugin.h"

class NearBranchTrampolinePlugin : public RoutingPluginInterface {
  // @Return: if false will continue to iter next plugin
  bool Prepare(InterceptRouting *routing) {
    return false;
  };

  bool Active(InterceptRouting *routing);

  bool GenerateTrampolineBuffer(InterceptRouting *routing, void *src, void *dst);
};

#endif
