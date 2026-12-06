// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace AE::Asset {

inline constexpr std::size_t kMaximumPoseRouterIdBytes = 64U;
inline constexpr std::size_t kMaximumPoseRouterPayloadBytes = 4U * 1024U * 1024U;

/// A Pose Router as it is stored: the table (inputs, rows, results) as JSON text. The PoseDrive plugin owns what the
/// table means and validates it in full; the engine stores it so the asset has a GUID, is cooked with the project and
/// shows in the asset table, and checks only that the text is a JSON object whose "id" is the asset's router id.
struct PoseRouterAsset final {
    std::string routerId;
    std::string json;
    [[nodiscard]] bool operator==(const PoseRouterAsset&) const noexcept = default;
};

/// Whether the asset is storable: a bounded id of letters, digits, '_', '-' or '.', and JSON text within the size cap
/// that is an object whose "id" equals `routerId`.
[[nodiscard]] bool IsPoseRouterAssetValid(const PoseRouterAsset& asset) noexcept;

/// Writes `asset` to `path` as a `.ae*` envelope with `AssetKind::PoseRouter` (the payload is the JSON text). False
/// (logged) for an invalid asset or a failed write.
[[nodiscard]] bool SavePoseRouterAsset(const PoseRouterAsset& asset, const std::filesystem::path& path);

/// Loads `path`, filling `outAsset` only when the envelope is a PoseRouter and the contents validate.
[[nodiscard]] bool LoadPoseRouterAsset(const std::filesystem::path& path, PoseRouterAsset& outAsset);

} // namespace AE::Asset
