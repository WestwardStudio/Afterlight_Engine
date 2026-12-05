// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "plugin_manager.h"

#include <string_view>

namespace AE::PoseDrive {

/// Whether the plugin manager lists PoseDrive as switched on. A plugin that is switched off (or not found) adds nothing
/// to the editor.
[[nodiscard]] bool IsPoseDriveEnabled(const Plugins::PluginManager* manager);

/// Adds PoseDrive to the editor when it is switched on: the Pose Database asset type (the +Add menu entry under
/// Animation, Open) and its editor windows. False, with nothing added, when the plugin is off or already added.
[[nodiscard]] bool RegisterPoseDriveEditor(const Plugins::PluginManager* manager);

/// Takes it all away again; the entry leaves the +Add menu. False when nothing was added.
bool UnregisterPoseDriveEditor();

/// The asset type PoseDrive registers.
inline constexpr std::string_view kPoseDatabaseExtension = ".aeposedb";

} // namespace AE::PoseDrive
