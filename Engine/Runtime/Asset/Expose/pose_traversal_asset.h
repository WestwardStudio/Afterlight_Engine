// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace AE::Asset {

inline constexpr std::size_t kMaximumPoseTraversalIdBytes = 64U;
inline constexpr std::size_t kMaximumPoseTraversalPayloadBytes = 4U * 1024U * 1024U;

/// A Traversal rule set as it is stored: the table (rules, conditions, tags) as JSON text. The PoseDrive plugin owns what the
/// table means and validates it in full; the engine stores it so the asset has a GUID, is cooked with the project and
/// shows in the asset table, and checks only that the text is a JSON object whose "id" is the asset's rule set id.
struct PoseTraversalAsset final {
    std::string rulesId;
    std::string json;
    [[nodiscard]] bool operator==(const PoseTraversalAsset&) const noexcept = default;
};

/// Whether the asset is storable: a bounded id of letters, digits, '_', '-' or '.', and JSON text within the size cap
/// that is an object whose "id" equals `rulesId`.
[[nodiscard]] bool IsPoseTraversalAssetValid(const PoseTraversalAsset& asset) noexcept;

/// Writes `asset` to `path` as a `.ae*` envelope with `AssetKind::PoseTraversal` (the payload is the JSON text). False
/// (logged) for an invalid asset or a failed write.
[[nodiscard]] bool SavePoseTraversalAsset(const PoseTraversalAsset& asset, const std::filesystem::path& path);

/// Loads `path`, filling `outAsset` only when the envelope is a PoseTraversal and the contents validate.
[[nodiscard]] bool LoadPoseTraversalAsset(const std::filesystem::path& path, PoseTraversalAsset& outAsset);

} // namespace AE::Asset
