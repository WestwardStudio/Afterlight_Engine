// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

#include "animation_clip_asset.h"
#include "asset_database.h"
#include "i_asset_importer.h"

namespace AE::Asset {

enum class NativeSourceImportState { NotApplicable, Succeeded, Failed };
struct NativeSourceImportResult final {
    NativeSourceImportState state = NativeSourceImportState::NotApplicable;
    std::vector<std::filesystem::path> nativeFiles;
    std::filesystem::path archivedSource; // populated only by explicit legacy cleanup
};

/// A new external file drop, not a destructive migration of an existing project.
/// Import directly from the external source into the intended content folder without copying
/// the source file itself. Existing native or authoring paths are never overwritten; external
/// originals and resource files are never modified or removed. A supported model source that
/// cannot be published returns Failed, never NotApplicable (which authorizes raw copying).
/// The caller can offer an explicit
/// Keep Source workflow for unsupported formats, conflicts, or future reimport.
[[nodiscard]] NativeSourceImportResult ImportFreshNativeSource(
    const std::filesystem::path& source, const std::filesystem::path& prospectiveSourceCopy,
    const std::filesystem::path& contentRoot, IAssetImporter& importer, AssetDatabase& database,
    std::uint32_t maxTextureResolution = 2048U, bool requireModel = false);

/// Save a generated loose animation in the same lossless native representation used by
/// fresh imports. Validates the staged clip before replacing an existing regular file.
/// Authored SaveAnimationClipAsset keeps its existing JSON authoring semantics.
[[nodiscard]] bool SaveImportedLooseAnimation(const AnimationClipAsset& clip,
                                              const std::filesystem::path& destination);

/// Explicitly compact a legacy loose Content clip at its existing path (same external GUID),
/// independently of its raw source. Authored/retargeted values and metadata remain exact.
[[nodiscard]] bool CompactExistingLooseAnimation(const std::filesystem::path& path,
                                                 const std::filesystem::path& contentRoot);

/// External sibling of the project directory, not a folder under Content or the project.
[[nodiscard]] std::filesystem::path LegacyAnimationBackupRoot(const std::filesystem::path& contentRoot);

/// Explicit, reversible legacy cleanup. Archive only an animation-only FBX for which every
/// take already exists as an identical validated native clip. Keep the raw GUID resolving
/// to the backup outside Content. Authored/retargeted or ambiguous clips are not touched.
[[nodiscard]] NativeSourceImportResult ArchiveVerifiedLegacyAnimationFbx(
    const std::filesystem::path& source, const std::filesystem::path& contentRoot, AssetDatabase& database);
/// Reverse that move without overwriting a replacement source or changing its GUID.
[[nodiscard]] std::filesystem::path RestoreArchivedAnimationFbx(const std::filesystem::path& archivedSource,
    const std::filesystem::path& contentRoot, AssetDatabase& database);

} // namespace AE::Asset
