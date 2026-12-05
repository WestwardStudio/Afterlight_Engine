// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "plugin_services_runtime.h"

#include "plugin_runtime_internal.h"

namespace AE::PluginRuntime {

bool RegisterRuntimePluginServices(Plugins::PluginServiceRegistry& registry) {
    return registry.Register(AE_SERVICE_GRAPH, GraphServiceTable(), AE_CAPABILITY_RUNTIME_GRAPH);
}

void UnregisterRuntimePluginServices(Plugins::PluginServiceRegistry& registry) {
    registry.Unregister(AE_SERVICE_GRAPH);
}

} // namespace AE::PluginRuntime
