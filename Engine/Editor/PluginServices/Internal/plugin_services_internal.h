// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "ae_assets.h"
#include "ae_ui.h"
#include "ae_windows.h"

#include "editor_asset_type_extension.h"
#include "prism/Icons.h"
#include "prism/Menu.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace AE::PluginServices {

/// The service tables; each lives for the whole run.
[[nodiscard]] const AeAssetsService* AssetsServiceTable() noexcept;

[[nodiscard]] const AeUiService* UiServiceTable() noexcept;
[[nodiscard]] const AeWindowsService* WindowsServiceTable() noexcept;

/// Cleared when a plugin unloads: a callback of the plugin that outlives it (a menu item, a window) checks it first.
using Alive = std::shared_ptr<std::atomic<bool>>;

/// An icon by the name plugins use ("save", "play", ...); None for an unknown name.
[[nodiscard]] prism::Icon IconNamed(const std::string& name);
/// Plugin menu items as editor menu items. Their actions do nothing once `alive` is cleared.
[[nodiscard]] std::vector<prism::MenuItem> ToMenu(const AeUiMenuItem* items, std::uint32_t count, const Alive& alive);

/// What an Entity Editor gets from the plugin that registered entity sessions: the session, after the plugin heard of
/// it. Null when that plugin is not loaded (or registered none).
[[nodiscard]] std::shared_ptr<Editor::IEntityEditorSession> MakePluginEntitySession(std::string_view pluginId,
                                                                                    const std::filesystem::path& entity);

/// Opens windows the plugins asked for; registered with the editor's window hosts.
void RegisterPluginWindowHost();
void UnregisterPluginWindowHost();

/// The thread that bound the editor (the UI thread); a default id while none is bound.
[[nodiscard]] std::thread::id BoundUiThread() noexcept;

} // namespace AE::PluginServices
