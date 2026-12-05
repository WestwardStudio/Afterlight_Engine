// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "plugin_service_registry.h"

namespace AE::Editor {
class Editor;
} // namespace AE::Editor

namespace AE::PluginServices {

/// Registers the editor's services (assets, ...) into `registry`. Call before plugins load. False when one of them
/// is registered already (nothing is left half registered).
[[nodiscard]] bool RegisterEditorPluginServices(Plugins::PluginServiceRegistry& registry);
void UnregisterEditorPluginServices(Plugins::PluginServiceRegistry& registry);

/// The editor the services act on (the project's files, the active services). Bound once the editor exists and
/// unbound before it goes; a service that needs it answers "nothing" while none is bound. UI thread only.
void BindEditor(Editor::Editor* editor) noexcept;
[[nodiscard]] Editor::Editor* BoundEditor() noexcept;

} // namespace AE::PluginServices
