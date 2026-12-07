// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "pose_traversal_asset.h"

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
    return !id.empty() && id.size() <= kMaximumPoseTraversalIdBytes && std::ranges::all_of(id, [](const char c) {
               return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
           });
}

} // namespace

bool IsPoseTraversalAssetValid(const PoseTraversalAsset& asset) noexcept {
    if (!GoodId(asset.rulesId) || asset.json.empty() || asset.json.size() > kMaximumPoseTraversalPayloadBytes) {
        return false;
    }
    try {
        const Json document = Json::parse(asset.json);
        return document.is_object() && document.contains("id") && document.at("id").is_string() &&
               document.at("id").get<std::string>() == asset.rulesId;
    } catch (const std::exception&) {
        return false;
    }
}

bool SavePoseTraversalAsset(const PoseTraversalAsset& asset, const std::filesystem::path& path) {
    if (!IsPoseTraversalAssetValid(asset)) {
        AE_ERROR("PoseTraversalAsset: refusing to save an invalid rule set to {}", path.string());
        return false;
    }
    const auto* const bytes = reinterpret_cast<const std::byte*>(asset.json.data());
    return WriteAeFile(path, AssetKind::PoseTraversal, std::vector<std::byte>(bytes, bytes + asset.json.size()));
}

bool LoadPoseTraversalAsset(const std::filesystem::path& path, PoseTraversalAsset& outAsset) {
    const std::optional<std::pair<AeFileHeader, std::vector<std::byte>>> file = ReadAeFile(path);
    if (!file.has_value() || file->first.assetType != AssetKind::PoseTraversal || file->second.empty() ||
        file->second.size() > kMaximumPoseTraversalPayloadBytes) {
        AE_ERROR("PoseTraversalAsset: invalid pose traversal envelope {}", path.string());
        return false;
    }
    try {
        PoseTraversalAsset candidate;
        candidate.json.assign(reinterpret_cast<const char*>(file->second.data()), file->second.size());
        const Json document = Json::parse(candidate.json);
        if (!document.is_object() || !document.contains("id") || !document.at("id").is_string()) {
            return false;
        }
        candidate.rulesId = document.at("id").get<std::string>();
        if (!IsPoseTraversalAssetValid(candidate)) {
            return false;
        }
        outAsset = std::move(candidate);
        return true;
    } catch (const std::exception& exception) {
        AE_ERROR("PoseTraversalAsset: failed to parse {}: {}", path.string(), exception.what());
        return false;
    }
}

} // namespace AE::Asset
