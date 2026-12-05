// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "plugin_service_registry.h"

namespace AE::PluginRuntime {

/// Registers the runtime's services (animation graph nodes, ...) into `registry`. Call before plugins load. False when
/// one of them is registered already (nothing is left half registered).
[[nodiscard]] bool RegisterRuntimePluginServices(Plugins::PluginServiceRegistry& registry);
void UnregisterRuntimePluginServices(Plugins::PluginServiceRegistry& registry);

} // namespace AE::PluginRuntime
