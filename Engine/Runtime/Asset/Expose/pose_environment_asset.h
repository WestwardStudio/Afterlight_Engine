// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace AE::Asset {

inline constexpr std::size_t kMaximumPoseEnvironmentIdBytes = 64U;
inline constexpr std::size_t kMaximumPoseEnvironmentPayloadBytes = 4U * 1024U * 1024U;

/// An Environment Profile as it is stored: the probe settings, shape settings and test scene as JSON text. The PoseDrive plugin owns what the
/// table means and validates it in full; the engine stores it so the asset has a GUID, is cooked with the project and
/// shows in the asset table, and checks only that the text is a JSON object whose "id" is the asset's profile id.
struct PoseEnvironmentAsset final {
    std::string profileId;
    std::string json;
    [[nodiscard]] bool operator==(const PoseEnvironmentAsset&) const noexcept = default;
};

/// Whether the asset is storable: a bounded id of letters, digits, '_', '-' or '.', and JSON text within the size cap
/// that is an object whose "id" equals `profileId`.
[[nodiscard]] bool IsPoseEnvironmentAssetValid(const PoseEnvironmentAsset& asset) noexcept;

/// Writes `asset` to `path` as a `.ae*` envelope with `AssetKind::PoseEnvironment` (the payload is the JSON text). False
/// (logged) for an invalid asset or a failed write.
[[nodiscard]] bool SavePoseEnvironmentAsset(const PoseEnvironmentAsset& asset, const std::filesystem::path& path);

/// Loads `path`, filling `outAsset` only when the envelope is a PoseEnvironment and the contents validate.
[[nodiscard]] bool LoadPoseEnvironmentAsset(const std::filesystem::path& path, PoseEnvironmentAsset& outAsset);

} // namespace AE::Asset
