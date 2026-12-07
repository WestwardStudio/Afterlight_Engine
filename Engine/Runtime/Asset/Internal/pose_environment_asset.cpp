// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "pose_environment_asset.h"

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
    return !id.empty() && id.size() <= kMaximumPoseEnvironmentIdBytes && std::ranges::all_of(id, [](const char c) {
               return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
           });
}

} // namespace

bool IsPoseEnvironmentAssetValid(const PoseEnvironmentAsset& asset) noexcept {
    if (!GoodId(asset.profileId) || asset.json.empty() || asset.json.size() > kMaximumPoseEnvironmentPayloadBytes) {
        return false;
    }
    try {
        const Json document = Json::parse(asset.json);
        return document.is_object() && document.contains("id") && document.at("id").is_string() &&
               document.at("id").get<std::string>() == asset.profileId;
    } catch (const std::exception&) {
        return false;
    }
}

bool SavePoseEnvironmentAsset(const PoseEnvironmentAsset& asset, const std::filesystem::path& path) {
    if (!IsPoseEnvironmentAssetValid(asset)) {
        AE_ERROR("PoseEnvironmentAsset: refusing to save an invalid profile to {}", path.string());
        return false;
    }
    const auto* const bytes = reinterpret_cast<const std::byte*>(asset.json.data());
    return WriteAeFile(path, AssetKind::PoseEnvironment, std::vector<std::byte>(bytes, bytes + asset.json.size()));
}

bool LoadPoseEnvironmentAsset(const std::filesystem::path& path, PoseEnvironmentAsset& outAsset) {
    const std::optional<std::pair<AeFileHeader, std::vector<std::byte>>> file = ReadAeFile(path);
    if (!file.has_value() || file->first.assetType != AssetKind::PoseEnvironment || file->second.empty() ||
        file->second.size() > kMaximumPoseEnvironmentPayloadBytes) {
        AE_ERROR("PoseEnvironmentAsset: invalid pose environment envelope {}", path.string());
        return false;
    }
    try {
        PoseEnvironmentAsset candidate;
        candidate.json.assign(reinterpret_cast<const char*>(file->second.data()), file->second.size());
        const Json document = Json::parse(candidate.json);
        if (!document.is_object() || !document.contains("id") || !document.at("id").is_string()) {
            return false;
        }
        candidate.profileId = document.at("id").get<std::string>();
        if (!IsPoseEnvironmentAssetValid(candidate)) {
            return false;
        }
        outAsset = std::move(candidate);
        return true;
    } catch (const std::exception& exception) {
        AE_ERROR("PoseEnvironmentAsset: failed to parse {}: {}", path.string(), exception.what());
        return false;
    }
}

} // namespace AE::Asset
