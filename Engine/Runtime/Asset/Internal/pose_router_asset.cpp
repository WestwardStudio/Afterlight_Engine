// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "pose_router_asset.h"

#include <algorithm>
#include <exception>
#include <optional>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "ae_file_envelope.h"
#include "logging_macros.h"

namespace AE::Asset {
namespace {

using Json = nlohmann::json;

[[nodiscard]] bool GoodId(const std::string& id) noexcept {
    return !id.empty() && id.size() <= kMaximumPoseRouterIdBytes && std::ranges::all_of(id, [](const char c) {
               return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
           });
}

} // namespace

bool IsPoseRouterAssetValid(const PoseRouterAsset& asset) noexcept {
    if (!GoodId(asset.routerId) || asset.json.empty() || asset.json.size() > kMaximumPoseRouterPayloadBytes) {
        return false;
    }
    try {
        const Json document = Json::parse(asset.json);
        return document.is_object() && document.contains("id") && document.at("id").is_string() &&
               document.at("id").get<std::string>() == asset.routerId;
    } catch (const std::exception&) {
        return false;
    }
}

bool SavePoseRouterAsset(const PoseRouterAsset& asset, const std::filesystem::path& path) {
    if (!IsPoseRouterAssetValid(asset)) {
        AE_ERROR("PoseRouterAsset: refusing to save an invalid router to {}", path.string());
        return false;
    }
    const auto* const bytes = reinterpret_cast<const std::byte*>(asset.json.data());
    return WriteAeFile(path, AssetKind::PoseRouter, std::vector<std::byte>(bytes, bytes + asset.json.size()));
}

bool LoadPoseRouterAsset(const std::filesystem::path& path, PoseRouterAsset& outAsset) {
    const std::optional<std::pair<AeFileHeader, std::vector<std::byte>>> file = ReadAeFile(path);
    if (!file.has_value() || file->first.assetType != AssetKind::PoseRouter || file->second.empty() ||
        file->second.size() > kMaximumPoseRouterPayloadBytes) {
        AE_ERROR("PoseRouterAsset: invalid pose router envelope {}", path.string());
        return false;
    }
    try {
        PoseRouterAsset candidate;
        candidate.json.assign(reinterpret_cast<const char*>(file->second.data()), file->second.size());
        const Json document = Json::parse(candidate.json);
        if (!document.is_object() || !document.contains("id") || !document.at("id").is_string()) {
            return false;
        }
        candidate.routerId = document.at("id").get<std::string>();
        if (!IsPoseRouterAssetValid(candidate)) {
            return false;
        }
        outAsset = std::move(candidate);
        return true;
    } catch (const std::exception& exception) {
        AE_ERROR("PoseRouterAsset: failed to parse {}: {}", path.string(), exception.what());
        return false;
    }
}

} // namespace AE::Asset
