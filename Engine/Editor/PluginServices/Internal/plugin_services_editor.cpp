// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "plugin_services_editor.h"

#include "plugin_services_internal.h"

namespace AE::PluginServices {

namespace {
Editor::Editor* g_editor = nullptr;
std::thread::id g_uiThread{};
} // namespace

void BindEditor(Editor::Editor* editor) noexcept {
    g_editor = editor;
    g_uiThread = editor != nullptr ? std::this_thread::get_id() : std::thread::id{};
}

std::thread::id BoundUiThread() noexcept {
    return g_uiThread;
}

Editor::Editor* BoundEditor() noexcept {
    return g_editor;
}

bool RegisterEditorPluginServices(Plugins::PluginServiceRegistry& registry) {
    if (!registry.Register(AE_SERVICE_ASSETS, AssetsServiceTable(), AE_CAPABILITY_EDITOR_ASSETS)) {
        return false;
    }
    if (!registry.Register(AE_SERVICE_UI, UiServiceTable(), AE_CAPABILITY_EDITOR_UI)) {
        registry.Unregister(AE_SERVICE_ASSETS);
        return false;
    }
    if (!registry.Register(AE_SERVICE_WINDOWS, WindowsServiceTable(), AE_CAPABILITY_EDITOR_WINDOWS)) {
        registry.Unregister(AE_SERVICE_UI);
        registry.Unregister(AE_SERVICE_ASSETS);
        return false;
    }
    if (!registry.Register(AE_SERVICE_VIEWPORT, ViewportServiceTable(), AE_CAPABILITY_EDITOR_VIEWPORT)) {
        registry.Unregister(AE_SERVICE_WINDOWS);
        registry.Unregister(AE_SERVICE_UI);
        registry.Unregister(AE_SERVICE_ASSETS);
        return false;
    }
    RegisterPluginWindowHost();
    return true;
}

void UnregisterEditorPluginServices(Plugins::PluginServiceRegistry& registry) {
    UnregisterPluginWindowHost();
    registry.Unregister(AE_SERVICE_VIEWPORT);
    registry.Unregister(AE_SERVICE_WINDOWS);
    registry.Unregister(AE_SERVICE_UI);
    registry.Unregister(AE_SERVICE_ASSETS);
}

} // namespace AE::PluginServices
