// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once
#include "ae_file_envelope.h"
#include "animation_external_node.h"
#include "i_scene_serializer.h"
#include <array>
#include <filesystem>
#include <optional>
#include <vector>

namespace AE::Editor::TraceGraphPersistence {
constexpr std::uintmax_t kTraceSceneLimit = 64U * 1024U * 1024U;
inline std::array<std::uint64_t, 3> TracePayloadRevision(const std::vector<std::byte>& bytes) {
    // Bounded retained history: store independent rolling hashes and length, not a full scene
    // in each undo entry. Every write also compares the current live payload with the disk bytes.
    std::uint64_t a = 14695981039346656037ULL, b = 0x9e3779b97f4a7c15ULL;
    for (const auto byte : bytes) {
        const auto x = std::to_integer<std::uint8_t>(byte);
        a = (a ^ x) * 1099511628211ULL;
        b = (b ^ (x + 0x9e3779b97f4a7c15ULL + (b << 6) + (b >> 2))) * 0xbf58476d1ce4e5b9ULL;
    }
    return {a, b, static_cast<std::uint64_t>(bytes.size())};
}
inline std::optional<std::vector<std::byte>> TraceReadScene(const std::filesystem::path& path) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size > kTraceSceneLimit) return std::nullopt;
    auto disk = Asset::ReadAeFile(path);
    if (!disk || disk->first.assetType != Asset::AssetKind::Scene ||
        size != Asset::kAeFileEnvelopeHeaderBytes + disk->second.size()) return std::nullopt;
    return std::move(disk->second);
}

// Called only after the editor has resolved the exact original owner and verified it
// is in the clean document restored from Play. This is the production save path.
inline bool WriteGraph(Scene::IEntityManager& entities, Scene::ISceneSerializer& serializer,
                       const std::filesystem::path& scene, const std::vector<Scene::Entity>& roots,
                       Scene::AnimationGraphComponent& graph, Scene::AnimationGraphNode& node,
                       const std::vector<Scene::AnimationExternalParameter>& expected,
                       const std::vector<Scene::AnimationExternalParameter>& wanted,
                       std::optional<std::array<std::uint64_t,3>>& revision) {
    if (node.externalParameters != expected || wanted == expected) return false;
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(scene, ec);
    constexpr auto writable = std::filesystem::perms::owner_write | std::filesystem::perms::group_write |
                              std::filesystem::perms::others_write;
    if (ec || !std::filesystem::is_regular_file(status) || (status.permissions() & writable) == std::filesystem::perms::none)
        return false;
    // Limit compare-and-save memory. Large or externally modified documents
    // are explicitly refused, rather than flushing unknown edits.
    const auto disk = TraceReadScene(scene);
    const auto current = serializer.SavePayloadToMemory(entities, roots, Asset::AssetKind::Scene);
    if (!disk || !current || *disk != *current || !revision ||
        revision != TracePayloadRevision(*current)) return false;

    auto replacement = wanted; // Allocate before modifying the live graph.
    node.externalParameters.swap(replacement);
    std::optional<std::array<std::uint64_t, 3>> nextRevision;
    bool saved = false;
    try {
        const auto next = serializer.SavePayloadToMemory(entities, roots, Asset::AssetKind::Scene);
        if (next && next->size() <= kTraceSceneLimit && Scene::DescribeAnimationGraphProblem(graph).empty() &&
            Scene::ValidateAnimationExternalNode(node).empty()) {
            nextRevision = TracePayloadRevision(*next);
            // Another process may have published a new level while validating.
            const auto latest = TraceReadScene(scene);
            if (latest && *latest == *disk)
                saved = serializer.Save(entities, roots, scene, Asset::AssetKind::Scene);
        }
    } catch (...) { saved = false; }
    if (!saved) {
        node.externalParameters.swap(replacement);
        return false;
    }
    revision = nextRevision;
    return true;

}
} // namespace AE::Editor::TraceGraphPersistence
