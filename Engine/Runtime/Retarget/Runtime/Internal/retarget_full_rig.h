// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <unordered_map>
#include <vector>

#include "retarget_conform.h"

namespace AE::Retarget::FullRig {
using Math::Quaternion;
using Math::Vector3;

enum class Mode { Bend, Twist, Follow, Pole };
struct Driver {
    std::size_t bone, parent, target;
    Mode mode;
    float gain, radius;
    Vector3 axis{};
    std::size_t proximal{};
};

// Resolve reference frames once per clip or mesh. Authored tracks take precedence.
inline std::vector<Driver> BuildDrivers(const ConformedRig& rig, const std::vector<WorldTransform>& rest) {
    std::vector<Driver> drivers;
    const auto& bones = rig.skeleton.bones;
    if (!rig.fullRig || rest.size() != bones.size() || rig.added.size() != bones.size()) return drivers;
    std::unordered_map<std::string, std::size_t> byName;
    for (std::size_t i = 0; i < bones.size(); ++i) byName.emplace(bones[i].name, i);
    for (std::size_t i = 0; i < bones.size(); ++i) {
        if (!rig.added[i] || bones[i].parent < 0) continue;
        const auto parent = static_cast<std::size_t>(bones[i].parent);
        const auto& n = bones[i].name;
        const std::string side = n.ends_with("_l") ? "_l" : "_r";
        const auto add = [&](const std::string& target, float gain, float radius, Mode mode = Mode::Bend) {
            const auto it = byName.find(target);
            if (it == byName.end()) return;
            const auto t = it->second;
            Driver d{i, parent, t, mode, gain, radius * rig.heightScale};
            if (mode == Mode::Pole && bones[t].parent >= 0)
                d.proximal = static_cast<std::size_t>(bones[t].parent);
            if (mode == Mode::Twist) {
                const auto segment = rest[t].position - rest[parent].position;
                const float length = Math::Length(segment);
                if (length < 1e-6F) return;
                d.axis = segment * (1.F / length);
                d.gain = std::clamp(Math::Dot(rest[i].position - rest[parent].position, d.axis) / length, 0.F, 1.F);
                d.radius = length * .46F;
            }
            drivers.push_back(d);
        };
        if (n.starts_with("upper_arm_twist_")) add("forearm" + side, 0.F, 0.F, Mode::Twist);
        else if (n.starts_with("forearm_twist_")) add("hand" + side, 0.F, 0.F, Mode::Twist);
        else if (n.starts_with("thigh_twist_")) add("shin" + side, 0.F, 0.F, Mode::Twist);
        else if (n.starts_with("shin_twist_")) add("foot" + side, 0.F, 0.F, Mode::Twist);
        else if (n.starts_with("elbow_pole_")) add("forearm" + side, 0.F, 0.F, Mode::Pole);
        else if (n.starts_with("elbow_")) add("upper_arm" + side, .48F, .105F);
        else if (n.starts_with("knee_pole_")) add("shin" + side, 0.F, 0.F, Mode::Pole);
        else if (n.starts_with("knee_") || n.starts_with("patella_")) add("thigh" + side, .5F, .13F);
        else if (n.starts_with("hip_") && n.ends_with("_corrective" + side)) add("pelvis", .4F, .16F);
        else if (n.starts_with("shoulder_") && n.ends_with("_corrective" + side)) add("clavicle" + side, .4F, .14F);
        else if (n.starts_with("scapula_") || n.starts_with("pectoral_")) add("upper_arm" + side, .22F, .16F);
        else if (n.starts_with("back_0")) add("upper_arm" + side, .15F, .17F);
        else if (n.starts_with("biceps_") || n.starts_with("triceps_")) add("forearm" + side, .18F, .105F);
        else if (n.starts_with("quadriceps_")) add("shin" + side, .16F, .15F);
        else if (n.starts_with("calf_")) add("thigh" + side, .14F, .14F);
        else if (n.starts_with("glute_")) add("thigh" + side, .25F, .16F);
        else if (n.starts_with("abdomen_") || n.starts_with("torso_")) add("spine_05", .25F, .18F);
        else if (n.starts_with("wrist_")) add("hand" + side, .5F, .075F);
        else if (n.starts_with("palm_")) add("forearm" + side, .22F, .075F);
        else if (n.starts_with("ankle_")) add("foot" + side, .45F, .10F);
        else if (n == "pelvis_ik") add("pelvis", 0.F, 0.F, Mode::Follow);
    }
    return drivers;
}

// Relative motion cancels global turns. Project only the roll onto each twist axis.
inline void Drive(const std::vector<Driver>& drivers, const std::vector<WorldTransform>& rest,
                  std::vector<WorldTransform>& world) {
    const auto motion = [&](std::size_t i) {
        return Math::Multiply(world[i].rotation, Math::Conjugate(rest[i].rotation));
    };
    for (const Driver& d : drivers) {
        auto& helper = world[d.bone];
        if (d.mode == Mode::Follow || d.mode == Mode::Pole) {
            const auto frame = motion(d.mode == Mode::Pole ? d.proximal : d.target);
            helper.position = world[d.target].position +
                Math::RotateVector(frame, rest[d.bone].position - rest[d.target].position);
            helper.rotation = Math::Multiply(frame, rest[d.bone].rotation);
            continue;
        }
        const auto parent = motion(d.parent);
        auto delta = Math::Multiply(Math::Conjugate(parent), motion(d.target));
        if (d.mode == Mode::Twist) {
            const auto v = d.axis * Math::Dot(Vector3{delta.x, delta.y, delta.z}, d.axis);
            if (!Math::TryNormalize(Quaternion{v.x, v.y, v.z, delta.w}, delta)) continue;
        }
        Quaternion correction{};
        if (Math::TrySlerp(Quaternion{}, delta, d.gain, correction))
            helper.rotation = Math::Multiply(parent, Math::Multiply(correction, rest[d.bone].rotation));
    }
}

inline void Redistribute(Asset::MeshAsset& mesh, const ConformedRig& rig, const std::vector<WorldTransform>& bind) {
    const auto drivers = BuildDrivers(rig, bind);
    std::vector<std::vector<const Driver*>> candidates(bind.size());
    for (const auto& d : drivers) {
        if (d.radius <= 0.F) continue;
        auto carrier = d.parent;
        while (rig.added[carrier] && rig.skeleton.bones[carrier].parent >= 0)
            carrier = static_cast<std::size_t>(rig.skeleton.bones[carrier].parent);
        if (!rig.added[carrier]) candidates[carrier].push_back(&d);
    }
    const auto related = [&](std::size_t ancestor, std::size_t child) {
        for (int depth = 0; depth < 4 && child < rig.referenceOfBone.size(); ++depth) {
            if (rig.referenceOfBone[child] < 0) break;
            if (ancestor == child) return true;
            child = static_cast<std::size_t>(rig.skeleton.bones[child].parent);
        }
        return false;
    };
    struct Share { std::size_t source{}, bone{}; float weight{}; };
    constexpr auto slots = Asset::kMaxJointInfluences;
    for (std::size_t v = 0; v < mesh.vertices.size(); ++v) {
        auto& skin = mesh.skinningInfluences[v];
        std::array<Share, slots> best{};
        // Coalesce end sites collapsed onto the same parent.
        for (std::size_t i = 0; i < slots; ++i) {
            for (std::size_t j = i + 1; j < slots; ++j) {
                if (skin.joints[i] == skin.joints[j]) {
                    skin.weights[i] += skin.weights[j];
                    skin.weights[j] = 0.F;
                }
            }
            if (skin.weights[i] <= 0.F) continue;
            for (const Driver* d : candidates[skin.joints[i]]) {
                const Vector3 offset = mesh.vertices[v].position - bind[d->bone].position;
                const float falloff = 1.F - Math::LengthSquared(offset) / (d->radius * d->radius);
                if (falloff <= 0.F) continue;
                const float share = d->mode == Mode::Twist ? .26F : .28F;
                Share item{i, d->bone, skin.weights[i] * share * falloff * falloff};
                for (auto& entry : best) if (item.weight > entry.weight) std::swap(entry, item);
            }
        }
        const auto original = skin;
        std::array<bool, slots> replaced{};
        for (const auto& item : best) {
            if (item.weight < 1e-4F) break;
            const auto source = item.source;
            if (replaced[source]) continue;
            // Prefer empty slots. Only fold tiny related influences back into a donor.
            std::size_t slot = slots;
            for (std::size_t j = 0; j < slots; ++j) {
                if (j == source || replaced[j]) continue;
                if (skin.weights[j] == 0.F) { slot = j; break; }
                if (skin.weights[j] >= std::min(.05F, item.weight) ||
                    (slot < slots && skin.weights[j] >= skin.weights[slot])) continue;
                const auto a = skin.joints[source], b = skin.joints[j];
                if (related(a, b) || related(b, a)) slot = j;
            }
            if (slot == slots) continue;
            const float transfer = std::min(item.weight, skin.weights[source] - .45F * original.weights[source]);
            if (transfer <= 1e-5F) continue;
            replaced[slot] = true;
            skin.weights[source] += skin.weights[slot] - transfer;
            skin.weights[slot] = transfer;
            skin.joints[slot] = static_cast<std::uint32_t>(item.bone);
        }
    }
}
} // namespace AE::Retarget::FullRig
