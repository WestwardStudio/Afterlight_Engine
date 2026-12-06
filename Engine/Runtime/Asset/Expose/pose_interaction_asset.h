// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace AE::Asset {

inline constexpr std::size_t kMaximumPoseInteractionIdBytes = 64U;
inline constexpr std::size_t kMaximumPoseInteractionPayloadBytes = 4U * 1024U * 1024U;

/// An Interaction Set as it is stored: the roles, links, start conditions and correction window as JSON text. The PoseDrive plugin owns what the
/// table means and validates it in full; the engine stores it so the asset has a GUID, is cooked with the project and
/// shows in the asset table, and checks only that the text is a JSON object whose "id" is the asset's set id.
struct PoseInteractionAsset final {
    std::string setId;
    std::string json;
    [[nodiscard]] bool operator==(const PoseInteractionAsset&) const noexcept = default;
};

/// Whether the asset is storable: a bounded id of letters, digits, '_', '-' or '.', and JSON text within the size cap
/// that is an object whose "id" equals `setId`.
[[nodiscard]] bool IsPoseInteractionAssetValid(const PoseInteractionAsset& asset) noexcept;

/// Writes `asset` to `path` as a `.ae*` envelope with `AssetKind::PoseInteraction` (the payload is the JSON text). False
/// (logged) for an invalid asset or a failed write.
[[nodiscard]] bool SavePoseInteractionAsset(const PoseInteractionAsset& asset, const std::filesystem::path& path);

/// Loads `path`, filling `outAsset` only when the envelope is a PoseInteraction and the contents validate.
[[nodiscard]] bool LoadPoseInteractionAsset(const std::filesystem::path& path, PoseInteractionAsset& outAsset);

} // namespace AE::Asset
