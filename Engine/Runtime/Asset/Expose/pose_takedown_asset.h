// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace AE::Asset {

inline constexpr std::size_t kMaximumPoseTakedownIdBytes = 64U;
inline constexpr std::size_t kMaximumPoseTakedownPayloadBytes = 4U * 1024U * 1024U;

/// An Takedown Set as it is stored: the rows (a pair, an anchor, tolerances and what each character does at an end) as JSON text. The PoseDrive plugin owns what the
/// table means and validates it in full; the engine stores it so the asset has a GUID, is cooked with the project and
/// shows in the asset table, and checks only that the text is a JSON object whose "id" is the asset's set id.
struct PoseTakedownAsset final {
    std::string setId;
    std::string json;
    [[nodiscard]] bool operator==(const PoseTakedownAsset&) const noexcept = default;
};

/// Whether the asset is storable: a bounded id of letters, digits, '_', '-' or '.', and JSON text within the size cap
/// that is an object whose "id" equals `setId`.
[[nodiscard]] bool IsPoseTakedownAssetValid(const PoseTakedownAsset& asset) noexcept;

/// Writes `asset` to `path` as a `.ae*` envelope with `AssetKind::PoseTakedown` (the payload is the JSON text). False
/// (logged) for an invalid asset or a failed write.
[[nodiscard]] bool SavePoseTakedownAsset(const PoseTakedownAsset& asset, const std::filesystem::path& path);

/// Loads `path`, filling `outAsset` only when the envelope is a PoseTakedown and the contents validate.
[[nodiscard]] bool LoadPoseTakedownAsset(const std::filesystem::path& path, PoseTakedownAsset& outAsset);

} // namespace AE::Asset
