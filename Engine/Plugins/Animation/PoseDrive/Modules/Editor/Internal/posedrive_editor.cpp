// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_editor.h"

#include "editor_asset_type_extension.h"
#include "posedrive_database_window.h"
#include "posedrive_document.h"
#include "posedrive_entity_session.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace AE::PoseDrive {

namespace {

constexpr std::string_view kPluginId = "ae.posedrive";

/// The Pose Database windows. One window per database; opening one that is open again brings its window forward.
class PoseDriveWindowHost final : public Editor::IEditorAssetWindowHost {
public:
    void Open(const std::filesystem::path& path) {
        m_requests.push_back(path);
    }

    void Sync(Editor::Editor& editor, Editor::EditorHost& host) override {
        std::vector<std::filesystem::path> requests;
        requests.swap(m_requests);
        for (const std::filesystem::path& path : requests) {
            const auto open = std::ranges::find_if(m_windows, [&path](const std::unique_ptr<PoseDatabaseWindow>& window) {
                return window->Path() == path;
            });
            if (open != m_windows.end()) {
                (*open)->Focus();
                continue;
            }
            auto window = std::make_unique<PoseDatabaseWindow>(editor, host, path);
            if (window->Start()) {
                m_windows.push_back(std::move(window));
            }
        }
        std::erase_if(m_windows, [](const std::unique_ptr<PoseDatabaseWindow>& window) { return !window->Sync(); });
    }

    void Render(Editor::Editor&, Editor::EditorHost&) override {
        for (const auto& window : m_windows) {
            window->Render();
        }
    }

    void Shutdown(Editor::Editor&, Editor::EditorHost&) override {
        m_requests.clear();
        m_windows.clear();
    }

private:
    std::vector<std::filesystem::path> m_requests;
    std::vector<std::unique_ptr<PoseDatabaseWindow>> m_windows;
};

std::shared_ptr<PoseDriveWindowHost> g_host;

} // namespace

bool IsPoseDriveEnabled(const Plugins::PluginManager* manager) {
    if (manager == nullptr) {
        return false;
    }
    const Plugins::PluginInfo* info = manager->Find(kPluginId);
    return info != nullptr && info->enabled;
}

bool RegisterPoseDriveEditor(const Plugins::PluginManager* manager) {
    if (g_host || !IsPoseDriveEnabled(manager)) {
        return false;
    }
    auto host = std::make_shared<PoseDriveWindowHost>();
    Editor::EditorAssetTypeExtension type;
    type.extension = std::string(kPoseDatabaseExtension);
    type.label = "Pose Database";
    type.addGroup = "Animation";
    type.create = [](const std::filesystem::path& path) { return CreateStarterPoseDatabase(path); };
    type.open = [weak = std::weak_ptr<PoseDriveWindowHost>(host)](const std::filesystem::path& path) {
        const auto strong = weak.lock();
        if (!strong) {
            return false;
        }
        strong->Open(path);
        return true;
    };
    Editor::EditorAssetTypeRegistry& registry = Editor::EditorAssetTypes();
    if (!registry.Register(std::move(type))) {
        return false;
    }
    if (!registry.RegisterWindowHost(host)) {
        registry.Unregister(std::string(kPoseDatabaseExtension));
        return false;
    }
    if (!registry.RegisterEntitySessions(&g_host, [](Editor::Editor& editor, Editor::EditorHost& host,
                                                         const std::filesystem::path& entity) {
            return MakePoseDriveEntitySession(editor, host, entity);
        })) {
        registry.UnregisterWindowHost(host.get());
        registry.Unregister(std::string(kPoseDatabaseExtension));
        return false;
    }
    g_host = std::move(host);
    return true;
}

bool UnregisterPoseDriveEditor() {
    if (!g_host) {
        return false;
    }
    Editor::EditorAssetTypeRegistry& registry = Editor::EditorAssetTypes();
    registry.UnregisterEntitySessions(&g_host);
    registry.UnregisterWindowHost(g_host.get());
    registry.Unregister(std::string(kPoseDatabaseExtension));
    g_host.reset();
    return true;
}

} // namespace AE::PoseDrive
