// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

#include "asset_database.h"
#include "i_asset_importer.h"

namespace AE::Asset {

enum class NativeSourceImportState { NotApplicable, Succeeded, Failed };
struct NativeSourceImportResult final {
    NativeSourceImportState state = NativeSourceImportState::NotApplicable;
    std::vector<std::filesystem::path> nativeFiles;
};

/// A new external file drop, not a destructive migration of an existing project.
/// Import directly from the external source into the intended content folder without copying
/// the source file itself. Existing native or authoring paths are never overwritten; external
/// originals and resource files are never modified or removed. The caller can offer an explicit
/// Keep Source workflow for unsupported formats, conflicts, or future reimport.
[[nodiscard]] NativeSourceImportResult ImportFreshNativeSource(
    const std::filesystem::path& source, const std::filesystem::path& prospectiveSourceCopy,
    const std::filesystem::path& contentRoot, IAssetImporter& importer, AssetDatabase& database,
    std::uint32_t maxTextureResolution = 2048U);

} // namespace AE::Asset
