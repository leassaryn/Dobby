#include "backend/routing/routing_plugin/routing_plugin.h"

LiteMutableArray *RoutingPluginManager::plugins;

RoutingPluginInterface *RoutingPluginManager::near_branch_trampoline = nullptr;
bool RoutingPluginManager::automatic_near_branch = true;

void RoutingPluginManager::registerPlugin(const char *, RoutingPluginInterface *plugin) {

  if (RoutingPluginManager::plugins == nullptr) {
    RoutingPluginManager::plugins = new LiteMutableArray(8);
  }

  RoutingPluginManager::plugins->pushObject(reinterpret_cast<LiteObject *>(plugin));
}
