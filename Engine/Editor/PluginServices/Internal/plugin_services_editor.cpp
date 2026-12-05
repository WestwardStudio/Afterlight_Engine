// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "plugin_services_editor.h"

#include "plugin_services_internal.h"

namespace AE::PluginServices {

namespace {
Editor::Editor* g_editor = nullptr;
} // namespace

void BindEditor(Editor::Editor* editor) noexcept {
    g_editor = editor;
}

Editor::Editor* BoundEditor() noexcept {
    return g_editor;
}

bool RegisterEditorPluginServices(Plugins::PluginServiceRegistry& registry) {
    if (!registry.Register(AE_SERVICE_ASSETS, AssetsServiceTable(), AE_CAPABILITY_EDITOR_ASSETS)) {
        return false;
    }
    return true;
}

void UnregisterEditorPluginServices(Plugins::PluginServiceRegistry& registry) {
    registry.Unregister(AE_SERVICE_ASSETS);
}

} // namespace AE::PluginServices
