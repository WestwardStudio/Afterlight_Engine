// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include <string_view>
#include <vector>

#include "mesh_component.h"
#include "mesh_asset.h"

namespace AE::Render {

enum class FirstPersonDraw { Full, Legs, Arms, Hidden };

/// Applies only to skinned actors. Offscreen probes pass the invalid camera.
[[nodiscard]] constexpr FirstPersonDraw ResolveFirstPersonDraw(
    const Scene::MeshComponent& mesh, Scene::Entity view) noexcept {
    const bool owner = view != Scene::kInvalidEntity && view == mesh.firstPersonCamera;
    if (mesh.firstPersonPart == Scene::FirstPersonPart::Arms)
        return owner ? FirstPersonDraw::Arms : FirstPersonDraw::Hidden;
    if (mesh.firstPersonPart == Scene::FirstPersonPart::Body && owner)
        return FirstPersonDraw::Legs;
    return FirstPersonDraw::Full;
}

[[nodiscard]] constexpr bool FirstPersonCastsShadow(const Scene::MeshComponent& mesh) noexcept {
    return mesh.firstPersonPart != Scene::FirstPersonPart::Arms;
}

/// The camera faces local -Z. The supplied tag must use the same camera basis.
/// Use the reference tag so authored movement relative to it survives animation.
[[nodiscard]] inline Math::Matrix4x4 FirstPersonArmWorld(const Math::Matrix4x4& cameraWorld,
                                                         const Math::Matrix4x4& inverseReferenceTag) noexcept {
    return cameraWorld * inverseReferenceTag;
}

struct FirstPersonLegs {
    std::vector<std::uint32_t> indices;
    std::vector<Asset::MeshSurface> surfaces;
};

/// Build once per bound body. Keep the original vertex numbering, skinning,
/// surface order and material slots. Never edit the full shadow index buffer.
[[nodiscard]] inline FirstPersonLegs BuildFirstPersonLegs(const Asset::MeshAsset& mesh) {
    FirstPersonLegs out;
    if (mesh.skinningInfluences.size() != mesh.vertices.size()) return out;
    std::vector<bool> leg(mesh.joints.size());
    for (std::size_t i = 0; i < mesh.joints.size(); ++i) {
        const auto& joint = mesh.joints[i];
        const std::string_view name = joint.name;
        const auto local = name.substr(name.find_last_of(':') + 1U);
        leg[i] = local == "thigh_l" || local == "thigh_r" || local == "LeftUpLeg" ||
                 local == "RightUpLeg" || (joint.parentIndex < i && leg[joint.parentIndex]);
    }
    std::vector<bool> keep(mesh.vertices.size());
    for (std::size_t i = 0; i < keep.size(); ++i) {
        const auto& skin = mesh.skinningInfluences[i];
        float weight = 0.F;
        for (std::size_t j = 0; j < Asset::kMaxJointInfluences; ++j) {
            if (skin.joints[j] < leg.size() && leg[skin.joints[j]]) weight += skin.weights[j];
        }
        keep[i] = weight >= .5F;
    }
    for (std::size_t i = 0; i < mesh.SurfaceCount(); ++i) {
        const auto src = mesh.GetSurface(i);
        if (src.firstIndex > mesh.indices.size() || src.indexCount > mesh.indices.size() - src.firstIndex ||
            src.indexCount % 3U != 0U) return {};
        Asset::MeshSurface range{static_cast<std::uint32_t>(out.indices.size()), 0U, src.materialSlot};
        for (std::size_t j = src.firstIndex; j < std::size_t(src.firstIndex) + src.indexCount; j += 3U) {
            const auto a = mesh.indices[j], b = mesh.indices[j + 1], c = mesh.indices[j + 2];
            if (a >= keep.size() || b >= keep.size() || c >= keep.size()) return {};
            if (keep[a] && keep[b] && keep[c]) {
                out.indices.insert(out.indices.end(), {a, b, c});
                range.indexCount += 3U;
            }
        }
        out.surfaces.push_back(range);
    }
    return out;
}

} // namespace AE::Render
