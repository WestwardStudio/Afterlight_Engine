// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>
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

/// The camera faces local -Z. A Y-forward, Z-up socket imported into a
/// Y-up mesh needs a quarter turn. Native camera-space tags stay unchanged.
/// Use the reference tag so authored movement relative to it survives animation.
[[nodiscard]] inline Math::Matrix4x4 FirstPersonArmWorld(const Math::Matrix4x4& cameraWorld,
                                                         const Math::Matrix4x4& inverseReferenceTag) noexcept {
    if (inverseReferenceTag.m[2][1] > .999F && inverseReferenceTag.m[1][2] > .999F) {
        auto basis = Math::Matrix4x4::Identity();
        basis.m[1][1] = basis.m[2][2] = 0.F;
        basis.m[1][2] = 1.F;
        basis.m[2][1] = -1.F;
        return cameraWorld * basis * inverseReferenceTag;
    }
    return cameraWorld * inverseReferenceTag;
}

/// Apply a height-dependent offset in mesh space only to the owner's draw.
/// Pivot on the sole plane so the ground contact stays fixed. The shadow
/// and observer draws reuse the original pose and entity transform.
[[nodiscard]] inline Math::Matrix4x4 OwnerBodyTransform(const Math::Quaternion& viewRotation,
                                                        float floorY) noexcept {
    const auto forward = Math::RotateVector(viewRotation, {0.F, 0.F, -1.F});
    const float down = std::asin(std::clamp(-forward.y, -1.F, 1.F)) * 180.F / std::numbers::pi_v<float>;
    const float t = std::clamp((down - 30.F) / 35.F, 0.F, 1.F);
    // Initial clearance keeps collar gear behind the camera before the pitch ramp.
    const float retreat = .115F + .240F * t * t * (3.F - 2.F * t);
    auto result = Math::Matrix4x4::Identity();
    result.m[2][1] = -retreat;
    result.m[2][3] = retreat * floorY;
    return result;
}

struct FirstPersonLegs {
    std::vector<std::uint32_t> indices;
    std::vector<Asset::MeshSurface> surfaces;
};

/// Build once per bound body. Keep the original vertex numbering, skinning,
/// surface order and material slots. Never edit the full shadow index buffer.
[[nodiscard]] inline FirstPersonLegs BuildFirstPersonLegs(const Asset::MeshAsset& mesh, bool includeTorso = false) {
    FirstPersonLegs out;
    if (mesh.skinningInfluences.size() != mesh.vertices.size()) return out;
    std::vector<bool> leg(mesh.joints.size());
    for (std::size_t i = 0; i < mesh.joints.size(); ++i) {
        const auto& joint = mesh.joints[i];
        const std::string_view name = joint.name;
        const auto local = name.substr(name.find_last_of(':') + 1U);
        leg[i] = local == "thigh_l" || local == "thigh_r" || local == "LeftUpLeg" ||
                 local == "RightUpLeg" || (joint.parentIndex < i && leg[joint.parentIndex]);
        if (includeTorso) {
            if (local == "pelvis" || local == "Hips") leg[i] = true;
            // Keep belt, vest and their attachments continuous with the legs.
            // End the owner mesh at the neck and shoulder branches.
            if (local.starts_with("neck") || local.starts_with("Neck") || local == "head" ||
                local == "Head" || local.starts_with("clavicle_") || local.starts_with("upper_arm_") ||
                local == "LeftShoulder" || local == "RightShoulder" || local == "LeftArm" || local == "RightArm")
                leg[i] = false;
        }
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
