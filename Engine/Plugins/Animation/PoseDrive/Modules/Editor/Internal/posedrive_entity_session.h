// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "editor_asset_type_extension.h"

#include <filesystem>
#include <memory>

namespace AE::PoseDrive {

/// The file beside an entity asset that names its Pose Database (one line, the database's path from the content root).
[[nodiscard]] std::filesystem::path EntityDatabaseLinkPath(const std::filesystem::path& entityAsset);
/// The linked database's path as stored (empty when there is no link).
[[nodiscard]] std::string ReadEntityDatabaseLink(const std::filesystem::path& entityAsset);
/// Writes the link; an empty `relative` removes it. False when the file could not be written.
bool WriteEntityDatabaseLink(const std::filesystem::path& entityAsset, const std::string& relative);

/// What the Pose Database adds to an Entity Editor: a slot beside the entity's tab to pick the database, and the
/// database's workspace as a tab of the row. Tabs open in the entity's window, not in a window of their own.
[[nodiscard]] std::shared_ptr<Editor::IEntityEditorSession> MakePoseDriveEntitySession(
    Editor::Editor& editor, Editor::EditorHost& host, const std::filesystem::path& entityAsset);

} // namespace AE::PoseDrive
