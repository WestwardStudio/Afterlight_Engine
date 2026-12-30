// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "bone_attachment_pass.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <limits>
#include "animation_clip_asset.h"
#include "animation_sequencer.h"
#include "animation_graph_component.h"
#include "animation_driver_component.h"
#include <cstddef>
#include <optional>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include "aim_offset_3d.h"
#include "animation_socket_3d.h"
#include "two_bone_ik_3d.h"
#include "camera_component.h"
#include "mesh_component.h"
#include "hierarchy_component.h"
#include "process_component.h"
#include "transform_component.h"
#include "world_transform_component.h"
#include "i_entity_manager.h"
#include "quaternion.h"
#include "bone_attachment_3d.h"
#include "skeleton_3d.h"
#include "i_scene_graph.h"
#include "scene_world_frame.h"

namespace AE::Scene {

namespace {

/// The process mode the scene graph resolved for `entity` on its last update, or the hierarchy
/// default for an entity it has not seen yet. Asking the graph rather than the entity's own
/// ProcessComponent is what lets an entity without one inherit its ancestors' answer.
[[nodiscard]] TickMode ResolvedTickMode(const ISceneGraph& sceneGraph, const Entity entity) {
    const std::optional<ResolvedObjectModes> modes = sceneGraph.TryGetResolvedObjectModes(entity);
    return modes.has_value() ? modes->process : TickMode::Running;
}

/// How many parents a chain may have before it is treated as malformed. The walks below are bounded
/// by this rather than trusting the hierarchy to be acyclic: a corrupted parent link must terminate
/// the pass, not hang the frame.
inline constexpr int kMaximumHierarchyDepth = 1024;

// The animated off-hand defines the neutral grip. Carry it with the aimed
// weapon, then solve the support arm in skeleton space without changing the clip.
void AlignSupportHand(Skeleton3DComponent& rig, const AimOffset3DComponent& settings, float weight) {
    if (!settings.leftHandIK || weight <= 0.F || settings.gripInfluence <= 0.F) return;
    const auto find = [&](std::string_view canonical, std::string_view alias) {
        for (std::uint32_t i = 0; i < rig.bones.size(); ++i) {
            std::string_view name = rig.bones[i].name;
            name.remove_prefix(name.rfind(':') + 1U);
            if (name == canonical || name == alias) return i;
        }
        return kInvalidSkeletonBoneIndex;
    };
    const auto left = find("hand_l", "LeftHand");
    const auto right = find("hand_r", "RightHand");
    if (left >= rig.bones.size() || right >= rig.bones.size()) return;
    const auto parent = [&](std::uint32_t i) { return static_cast<std::uint32_t>(rig.bones[i].parentIndex); };
    const auto middle = parent(left);
    if (middle != find("forearm_l", "LeftForeArm") || middle >= rig.bones.size()) return;
    const auto root = parent(middle);
    if (root != find("upper_arm_l", "LeftArm") || root >= rig.bones.size()) return;
    ObjectWorldFrame baseLeft, baseRight, aimed, shoulder, elbow, wrist, parentFrame;
    if (!TryResolveSkeletonBoneWorldFrame(rig, left, {}, baseLeft) ||
        !TryResolveSkeletonBoneWorldFrame(rig, right, {}, baseRight) ||
        !TryResolvePresentedBoneWorldFrame(rig, right, {}, aimed) ||
        !TryResolvePresentedBoneWorldFrame(rig, root, {}, shoulder) ||
        !TryResolvePresentedBoneWorldFrame(rig, middle, {}, elbow) ||
        !TryResolvePresentedBoneWorldFrame(rig, left, {}, wrist) ||
        !TryResolvePresentedBoneWorldFrame(rig, parent(root), {}, parentFrame)) return;
    const auto grip = Math::RotateVector(Math::Conjugate(baseRight.rotation), baseLeft.position - baseRight.position);
    const auto target = aimed.position + Math::RotateVector(aimed.rotation, grip + settings.gripOffset);
    const float influence = weight * settings.gripInfluence * .01F;
    const auto delta = [&](Math::Quaternion world, Math::Quaternion parentWorld, Math::Quaternion solved,
                           Math::Quaternion& result) {
        const auto local = Math::Multiply(Math::Conjugate(parentWorld), world);
        Math::Quaternion blended;
        if (!TryBlendTwoBoneIKRotation(local, solved, influence, blended)) return false;
        result = Math::Multiply(blended, Math::Conjugate(local));
        return true;
    };
    if (Math::LengthSquared(target - wrist.position) >= 1e-10F) {
        const auto solve = SolveTwoBoneIK({shoulder.position, elbow.position, wrist.position,
                                           parentFrame.rotation, shoulder.rotation, elbow.rotation}, target, {});
        if (!solve) return;
        Math::Quaternion upper, lower;
        if (!delta(shoulder.rotation, parentFrame.rotation, solve->rootLocalRotation, upper) ||
            !delta(elbow.rotation, shoulder.rotation, solve->middleLocalRotation, lower)) return;
        rig.aimOffsets.push_back({root, upper, false});
        rig.aimOffsets.push_back({middle, lower, false});
    }

    // Compensate for elbow rotation so the palm keeps its animated orientation on the grip.
    ObjectWorldFrame solvedElbow;
    if (!TryResolvePresentedBoneWorldFrame(rig, middle, {}, solvedElbow)) return;
    const auto gripRotation = Math::Multiply(Math::Conjugate(baseRight.rotation), baseLeft.rotation);
    Math::Quaternion palm;
    if (!TryBlendTwoBoneIKRotation(wrist.rotation, Math::Multiply(aimed.rotation, gripRotation),
                                   influence, palm)) return;
    const auto local = Math::Multiply(Math::Conjugate(elbow.rotation), wrist.rotation);
    const auto desired = Math::Multiply(Math::Conjugate(solvedElbow.rotation), palm);
    rig.aimOffsets.push_back({left, Math::Multiply(desired, Math::Conjugate(local)), false});
}

constexpr float kRad = std::numbers::pi_v<float> / 180.F;

float WrapAngle(float angle) {
    return std::remainder(angle, 2.F * std::numbers::pi_v<float>);
}

struct YawPose {
    float hips = 0.F;
    float upper = 0.F;
    float left = 0.F;
    float right = 0.F;
};

std::string_view TurnName(std::string_view name) {
    return name.substr(name.rfind(':') + 1U);
}

// Match only compatible leg tracks. Root motion and pelvis yaw have one owner,
// even when the imported take includes a rotating root or PoseDrive owns the base.
int LegSlot(std::string_view name) {
    constexpr std::string_view canonical[]{"thigh_l", "shin_l", "foot_l", "thigh_r", "shin_r", "foot_r"};
    constexpr std::string_view aliases[]{"LeftUpLeg", "LeftLeg", "LeftFoot", "RightUpLeg", "RightLeg", "RightFoot"};
    for (int i = 0; i < 6; ++i) {
        if (name == canonical[i] || name == aliases[i]) return i;
    }
    return -1;
}

bool SupportsTurn(const Asset::AnimationClipAsset& clip, const Skeleton3DComponent& rig) {
    if (!std::isfinite(clip.durationSeconds) || clip.durationSeconds <= 0.) return false;
    bool left = false, right = false;
    for (const auto& track : clip.bones) {
        const auto name = TurnName(track.bone);
        const int slot = LegSlot(name);
        if (slot < 0 || track.samples.size() < 2U) continue;
        if (std::none_of(rig.bones.begin(), rig.bones.end(),
                [&](const SkeletonBone& bone) { return TurnName(bone.name) == name; })) continue;
        if (slot < 3) left = true;
        else right = true;
    }
    return left && right;
}

bool BeginTurn(AimOffset3DComponent& a, float remaining, const Skeleton3DComponent& rig,
               const TurnClipResolver& clips) {
    auto& t = a.turn;
    const float distance = std::abs(remaining);
    const float requested = distance - a.turnResidual * kRad;
    if (distance >= a.turnThreshold * kRad) t.active = true;
    if (!t.active || requested <= std::min(a.turnDeadband * kRad, .5F * (a.turnThreshold - a.turnResidual) * kRad)) {
        t.active = false;
        return false;
    }
    t.contacts = {};
    t.clip = {};
    if (clips && a.turnMode != TurnMode::Procedural) {
        const auto ids = a.TurnClips();
        constexpr float angles[]{45.F, 90.F, 180.F};
        float best = std::numeric_limits<float>::max();
        for (int i = 0; i < 3; ++i) {
            const auto guid = ids[i + (remaining < 0.F ? 3 : 0)];
            if (guid == Asset::kInvalidAssetGuid) continue;
            const float nominal = angles[i] * kRad;
            const float error = std::abs(distance - nominal);
            // A fixed-size step must reduce the error, never oscillate across the goal.
            if (error >= best || (!a.warpTurn && error >= distance)) continue;
            const auto* clip = clips(guid);
            if (!clip || !SupportsTurn(*clip, rig)) continue;
            best = error;
            t.clip = guid;
            t.step = std::copysign(a.warpTurn ? requested : nominal, remaining);
            t.duration = std::max(a.minStepSeconds, static_cast<float>(clip->durationSeconds) / a.turnRate);
        }
        if (t.clip != Asset::kInvalidAssetGuid) {
            t.active = false;
            return true;
        }
    }
    if (a.turnMode == TurnMode::Animation || (a.turnMode == TurnMode::Hybrid && !a.turnFallback)) {
        t.active = false;
        return false;
    }
    // Split a long turn evenly instead of finishing it with a full-height
    // knee lift in the last few milliseconds of a tiny remainder.
    const float pairs = std::ceil(requested / (a.stepAngle * kRad));
    t.step = std::copysign(requested / pairs, remaining);
    t.active = pairs > 1.F;
    t.duration = std::max(a.minStepSeconds, std::abs(t.step) / (a.turnSpeed * kRad));
    return true;
}

// Track world heading even when first-person input rotates the player root.
// A step pair commits to its destination so reversing input can't teleport a planted foot.
YawPose AdvanceYaw(AimOffset3DComponent& a, const ObjectWorldFrame& model,
                   Math::Quaternion view, float dt, bool reset, bool graphTurn,
                   const Skeleton3DComponent& rig, const TurnClipResolver& clips) {
    auto& t = a.turn;
    if (!a.yawEnabled) {
        t = {};
        return {};
    }
    const auto facing = Math::RotateVector(model.rotation, {0.F, 0.F, -1.F});
    const float base = WrapAngle(std::atan2(-facing.x, -facing.z) + a.forwardYaw * kRad);
    const auto right = Math::RotateVector(view, {1.F, 0.F, 0.F});
    const float target = std::atan2(-right.z, right.x);
    if (!std::isfinite(dt) || dt < 0.F) dt = 0.F;
    if (reset || !t.initialized) {
        t = {model.position, base, target};
        t.initialized = true;
    }
    const auto travel = model.position - t.position;
    t.position = model.position;
    const bool moving = dt > 0.F && std::hypot(travel.x, travel.z) > a.stationarySpeed * dt;
    const float alpha = a.yawSmoothSeconds > 0.F ? -std::expm1(-dt / a.yawSmoothSeconds) : 1.F;
    t.aim = WrapAngle(t.aim + WrapAngle(target - t.aim) * alpha);
    if (moving) t.movingSeconds += dt;
    else if (dt > 0.F) t.movingSeconds = 0.F;
    if (graphTurn || !a.turnInPlace || (moving && t.movingSeconds >= a.motionGrace)) {
        t.heading = base;
        t.step = t.progress = 0.F;
        t.clip = {};
        t.active = false;
    } else {
        float budget = dt;
        while (budget > 0.F) {
            if (t.step == 0.F && !BeginTurn(a, WrapAngle(t.aim - t.heading), rig, clips)) break;
            const float needed = (1.F - t.progress) * t.duration;
            if (budget < needed) {
                t.progress += budget / t.duration;
                break;
            }
            budget -= needed;
            t.heading = WrapAngle(t.heading + t.step);
            t.step = t.progress = 0.F;
            t.clip = {};
        }
    }
    const auto ease = [](float x) { return x * x * (3.F - 2.F * x); };
    const float first = std::min(2.F * t.progress, 1.F);
    const float second = std::max(2.F * t.progress - 1.F, 0.F);
    const float left = t.step > 0.F ? first : second;
    const float rightPhase = t.step > 0.F ? second : first;
    const float start = WrapAngle(t.heading - base);
    YawPose pose;
    pose.hips = start + t.step * ease(t.progress);
    pose.upper = std::clamp(WrapAngle(t.aim - base - pose.hips), -a.yawRight * kRad, a.yawLeft * kRad);
    pose.left = start + t.step * ease(left);
    pose.right = start + t.step * ease(rightPhase);
    if (t.clip != Asset::kInvalidAssetGuid && !a.plantFeet) {
        pose.left = pose.right = pose.hips;
    }
    return pose;
}

struct TurnMotion {
    struct Joint {
        Math::Quaternion first{};
        Math::Quaternion delta{};
        bool sampled = false;
    };
    std::array<Joint, 6> joints{};
};

// Apply local deltas relative to the first key on top of the graph pose.
// Ignore track translations and global rotation so root motion cannot turn the player twice.
void ApplyTurnClip(Skeleton3DComponent& rig, const AimOffset3DComponent& settings,
                   const Asset::AnimationClipAsset& clip, float weight, TurnMotion& motion) {
    const auto& t = settings.turn;
    const float phase = t.progress;
    const auto ramp = [](float seconds, float fade) {
        if (fade <= 0.F) return 1.F;
        const float u = std::clamp(seconds / fade, 0.F, 1.F);
        return u * u * (3.F - 2.F * u);
    };
    const float blend = weight * std::min(ramp(phase * t.duration, settings.turnBlendIn),
                                          ramp((1.F - phase) * t.duration, settings.turnBlendOut));
    if (blend <= 0.F) return;
    for (const auto& track : clip.bones) {
        const auto name = TurnName(track.bone);
        const int slot = LegSlot(name);
        if (slot < 0 || track.samples.empty()) continue;
        const auto bone = std::find_if(rig.bones.begin(), rig.bones.end(),
            [&](const SkeletonBone& b) { return TurnName(b.name) == name; });
        if (bone == rig.bones.end()) continue;
        const auto index = static_cast<std::uint32_t>(bone - rig.bones.begin());
        const bool first = (slot < 3) == (t.step > 0.F);
        const float swing = std::clamp(phase * 2.F - (first ? 0.F : 1.F), 0.F, 1.F);
        // Keep the support leg on its original pose during the opposite half-step.
        const float mask = settings.plantFeet ? std::sin(std::numbers::pi_v<float> * swing) : 1.F;
        if (mask <= 0.F) continue;
        const auto sample = SampleAnimationTrack(track.samples, phase * clip.durationSeconds);
        const auto delta = Math::Multiply(sample.rotation, Math::Conjugate(track.samples.front().pose.rotation));
        Math::Quaternion offset;
        if (Math::TrySlerp({}, delta, blend * mask, offset)) {
            motion.joints[slot] = {track.samples.front().pose.rotation, offset, true};
            const auto before = std::find_if(rig.aimOffsets.begin(), rig.aimOffsets.end(),
                [index](const auto& entry) { return entry.bone == index; });
            rig.aimOffsets.insert(before, {index, offset, false});
        }
    }
}

// The graph pose has already been turned about the animated pelvis. Use this
// frame's ankle as the landing reference, including its lateral and forward
// offsets, toe-out and crouch. Only a contact is allowed to outlive a frame.
void AdaptTurnLeg(Skeleton3DComponent& rig, AimOffset3DComponent& a,
                  const ObjectWorldFrame& model, bool left, float heading, const TurnMotion& motion) {
    auto& t = a.turn;
    auto& contact = t.contacts[left ? 0 : 1];
    const bool first = left == (t.step > 0.F);
    const bool swinging = first == (t.progress < .5F);
    const bool procedural = t.clip == Asset::kInvalidAssetGuid;
    const float phase = std::clamp(t.progress * 2.F - (first ? 0.F : 1.F), 0.F, 1.F);
    if (!a.plantFeet) contact = {};
    if (!a.plantFeet && procedural && !swinging) return;

    const int slot = left ? 2 : 5;
    const auto foot = std::find_if(rig.bones.begin(), rig.bones.end(),
        [&](const SkeletonBone& b) { return LegSlot(TurnName(b.name)) == slot; });
    if (foot == rig.bones.end()) return;
    const auto ankle = static_cast<std::uint32_t>(foot - rig.bones.begin());
    const auto knee = static_cast<std::uint32_t>(foot->parentIndex);
    if (knee >= ankle || LegSlot(TurnName(rig.bones[knee].name)) != slot - 1) return;
    const auto hip = static_cast<std::uint32_t>(rig.bones[knee].parentIndex);
    if (hip >= knee || LegSlot(TurnName(rig.bones[hip].name)) != slot - 2) return;
    const auto pelvis = static_cast<std::uint32_t>(rig.bones[hip].parentIndex);
    ObjectWorldFrame end, middle, root, parent;
    if (pelvis >= hip || !TryResolvePresentedBoneWorldFrame(rig, ankle, model, end) ||
        !TryResolvePresentedBoneWorldFrame(rig, knee, model, middle) ||
        !TryResolvePresentedBoneWorldFrame(rig, hip, model, root) ||
        !TryResolvePresentedBoneWorldFrame(rig, pelvis, model, parent)) return;

    auto target = end.position;
    auto orientation = end.rotation;
    if (!procedural && (swinging || !a.plantFeet)) {
        // Transfer the clip's ankle displacement, not a second crouch. Evaluate
        // the reference and sampled chains with the same limb lengths. The
        // landing frame is taken from the live pose before any turn offsets.
        ObjectWorldFrame pivot, animated;
        if (!TryResolveSkeletonBoneWorldFrame(rig, pelvis, model, pivot) ||
            !TryResolveSkeletonBoneWorldFrame(rig, ankle, model, animated)) return;
        Math::Quaternion turn;
        if (!Math::TryMakeAxisAngle({0.F, 1.F, 0.F}, heading, turn)) return;
        const auto displacement = [&](bool sampled) {
            auto rotation = Math::Multiply(turn, pivot.rotation);
            Math::Vector3 point{};
            for (int j = 0; j < 2; ++j) {
                const auto& key = motion.joints[slot - 2 + j];
                auto local = key.sampled ? key.first : rig.bones[j == 0 ? hip : knee].localRotation;
                if (sampled) local = Math::Multiply(key.delta, local);
                rotation = Math::Multiply(rotation, local);
                const auto scale = j == 0 ? root.scale : middle.scale;
                const auto v = rig.bones[j == 0 ? knee : ankle].localPosition;
                point = point + Math::RotateVector(rotation, {scale.x * v.x, scale.y * v.y, scale.z * v.z});
            }
            return point;
        };
        target = pivot.position + Math::RotateVector(turn, animated.position - pivot.position) +
                 (displacement(true) - displacement(false));
    }
    if (!swinging && a.plantFeet && !contact.locked) {
        contact = {end.position, end.rotation, true};
    }
    if (contact.locked) {
        // Fade out the difference, not the animation itself. This also handles
        // a stance change or a crouch while the other foot was in the air.
        const float release = swinging ? phase : (first ? std::max(0.F, 4.F * t.progress - 3.F) : 0.F);
        const float u = std::min(1.F, release * (swinging ? 2.F : 1.F));
        const float lock = 1.F - u * u * (3.F - 2.F * u);
        target = target + (contact.position - target) * lock;
        if (!Math::TrySlerp(end.rotation, contact.rotation, lock, orientation)) return;
        if (u >= 1.F) contact = {};
    }

    const auto leg = end.position - root.position;
    const float reach = Math::Length(leg);
    if (reach < 1e-5F) return;
    if (swinging && procedural) {
        // A wide or staggered foot travels a longer chord than a foot close
        // to the pivot. Limit clearance by leg reach and the authored bend.
        const auto radius = end.position - parent.position;
        const float distance = 2.F * std::hypot(radius.x, radius.z) * std::sin(.5F * std::abs(t.step));
        const float halfBend = .5F * a.stepBend * kRad;
        const float clearance = reach * (1.F - std::cos(halfBend));
        const float arc = std::sin(std::numbers::pi_v<float> * phase);
        target.y += std::min(clearance, distance * std::sin(halfBend)) * arc * arc;
    }

    // Project the current knee off the hip-ankle line before lifting the
    // target. A straight knee has no bend plane, so use the rig's facing.
    const auto upper = middle.position - root.position;
    const auto axis = Math::Normalize(leg);
    auto pole = upper - axis * Math::Dot(axis, upper);
    if (Math::LengthSquared(pole) < 1e-8F * reach * reach) {
        Math::Quaternion facing;
        const float u = phase * phase * (3.F - 2.F * phase);
        if (!Math::TryMakeAxisAngle({0.F, 1.F, 0.F}, t.heading + t.step * u, facing)) return;
        pole = Math::RotateVector(facing, {0.F, 0.F, -1.F});
    }
    const auto delta = [](Math::Quaternion parentQ, Math::Quaternion original, Math::Quaternion solved) {
        return Math::Multiply(solved, Math::Conjugate(Math::Multiply(Math::Conjugate(parentQ), original)));
    };
    auto shin = middle.rotation;
    if (Math::LengthSquared(target - end.position) > 1e-10F) {
        const auto solution = SolveTwoBoneIK({root.position, middle.position, end.position,
            parent.rotation, root.rotation, middle.rotation}, target, pole);
        if (!solution) return;
        rig.aimOffsets.push_back({hip, delta(parent.rotation, root.rotation, solution->rootLocalRotation), false});
        rig.aimOffsets.push_back({knee, delta(root.rotation, middle.rotation, solution->middleLocalRotation), false});
        shin = Math::Multiply(Math::Multiply(parent.rotation, solution->rootLocalRotation),
                              solution->middleLocalRotation);
    }
    const auto local = Math::Multiply(Math::Conjugate(shin), orientation);
    rig.aimOffsets.push_back({ankle, delta(middle.rotation, end.rotation, local), false});
}

void AdaptTurnStance(Skeleton3DComponent& rig, AimOffset3DComponent& a, const ObjectWorldFrame& model,
                     const YawPose& yaw, const TurnMotion& motion) {
    if (!a.yawEnabled || a.turn.step == 0.F || rig.ragdollWeight > 0.F) {
        a.turn.contacts = {};
        return;
    }
    AdaptTurnLeg(rig, a, model, true, yaw.left, motion);
    AdaptTurnLeg(rig, a, model, false, yaw.right, motion);
}

// Pitch is measured from the camera's -Z forward. Convert the horizontal
// right axis to each animated parent's space, including imported bone roll.
void BuildAimOffsets(Skeleton3DComponent& rig, const Math::Quaternion& model,
                     const Math::Quaternion& camera, const AimOffset3DComponent& settings, float angle,
                     const YawPose& yaw, const TurnClipResolver& clips, TurnMotion& motion) {
    const auto forward = Math::RotateVector(camera, {0.F, 0.F, -1.F});
    auto right = Math::Cross(forward, {0.F, 1.F, 0.F});
    if (Math::LengthSquared(right) < 1e-10F) right = Math::RotateVector(camera, {1.F, 0.F, 0.F});
    if (!std::isfinite(rig.ragdollWeight)) return;
    const float weight = 1.F - std::clamp(rig.ragdollWeight, 0.F, 1.F);
    const float pitch = angle * weight;
    if (weight <= 0.F || rig.bones.empty() || rig.bones.size() > kMaximumSkeletonBones) return;
    const auto up = Math::RotateVector(Math::Conjugate(model), {0.F, 1.F, 0.F});
    if (settings.yawEnabled) {
        Math::Quaternion reference;
        if (!Math::TryMakeAxisAngle({0.F, 1.F, 0.F}, settings.forwardYaw * kRad, reference)) return;
        right = Math::RotateVector(Math::Multiply(model, reference), {1.F, 0.F, 0.F});
    }
    const auto axis = Math::RotateVector(Math::Conjugate(model), Math::Normalize(right));
    const auto localName = [](std::string_view name) { return name.substr(name.rfind(':') + 1U); };
    const auto spine = [](std::string_view name) {
        return (name.size() == 8U && name.starts_with("spine_0") && name.back() >= '1' && name.back() <= '9') ||
               name == "Spine" || name == "Spine1" || name == "Spine2";
    };
    const auto count = std::count_if(rig.bones.begin(), rig.bones.end(),
        [&](const SkeletonBone& bone) { return spine(localName(bone.name)); });
    if (count == 0) return;

    // Each branch inherits its parent contribution. Add only the difference.
    struct Frame {
        Math::Quaternion rotation{};
        Math::Quaternion applied{};
        float share = 0.F;
        float heading = 0.F;
    };
    std::vector<Frame> frames(rig.bones.size());
    for (std::uint32_t i = 0; i < rig.bones.size(); ++i) {
        const auto& bone = rig.bones[i];
        const auto name = localName(bone.name);
        if (bone.parentIndex >= static_cast<std::int32_t>(i)) {
            rig.aimOffsets.clear();
            return;
        }
        const Frame parent = bone.parentIndex < 0 ? Frame{} : frames[bone.parentIndex];
        const bool shoulder = name == "clavicle_l" || name == "clavicle_r" ||
                              name == "LeftShoulder" || name == "RightShoulder";
        float share = parent.share;
        if (spine(name)) share += settings.spineInfluence * .01F / static_cast<float>(count);
        else if (shoulder) share = settings.shoulderInfluence * .01F;
        else if (name == "neck_01" || name == "Neck") share = settings.neckInfluence * .01F;
        else if (name == "head" || name == "Head") share = settings.headInfluence * .01F;
        else if (settings.weaponAlignment && (name == "hand_r" || name == "RightHand"))
            share = settings.weaponInfluence * .01F;
        auto rotation = rig.pose.size() == rig.bones.size() ? rig.pose[i].rotation : bone.localRotation;
        float heading = parent.heading;
        const bool thigh = name == "thigh_l" || name == "thigh_r" || name == "LeftUpLeg" || name == "RightUpLeg";
        if (settings.yawEnabled) {
            const bool left = name.ends_with("_l") || name.starts_with("Left");
            if (name == "pelvis" || name == "Hips") heading = yaw.hips;
            else if (thigh) {
                heading = left ? yaw.left : yaw.right;
            } else if (spine(name)) {
                if (name == "Spine" || name == "spine_01") heading = yaw.hips;
                heading += yaw.upper * settings.spineYaw * .01F / static_cast<float>(count);
            } else if (shoulder) heading = yaw.hips + yaw.upper * settings.shoulderYaw * .01F;
            else if (name == "neck_01" || name == "Neck") heading = yaw.hips + yaw.upper * settings.neckYaw * .01F;
            else if (name == "head" || name == "Head") heading = yaw.hips + yaw.upper * settings.headYaw * .01F;
            else if (settings.weaponAlignment && (name == "hand_r" || name == "RightHand"))
                heading = yaw.hips + yaw.upper * settings.weaponYaw * .01F;
        }
        auto applied = parent.applied;
        if (!settings.yawEnabled && pitch != 0.F && share != parent.share) {
            // Preserve the pitch-only path for legacy camera bindings.
            Math::Quaternion offset;
            const auto localAxis = Math::RotateVector(Math::Conjugate(parent.rotation), axis);
            if (!Math::TryMakeAxisAngle(localAxis, pitch * (share - parent.share), offset)) {
                rig.aimOffsets.clear();
                return;
            }
            rig.aimOffsets.push_back({i, offset, shoulder});
            rotation = Math::Multiply(offset, rotation);
        } else if (heading != parent.heading || (pitch != 0.F && share != parent.share)) {
            Math::Quaternion turn, tilt;
            if (!Math::TryMakeAxisAngle(up, heading * weight, turn) ||
                !Math::TryMakeAxisAngle(axis, pitch * share, tilt)) {
                rig.aimOffsets.clear();
                return;
            }
            // Compose absolute contributions, then remove the parent's contribution.
            // Subtracting Euler angles would twist the weapon on simultaneous pitch and yaw.
            applied = Math::Multiply(turn, tilt);
            const auto delta = Math::Multiply(applied, Math::Conjugate(parent.applied));
            Math::Quaternion offset;
            const auto local = Math::Multiply(Math::Multiply(Math::Conjugate(parent.rotation), delta), parent.rotation);
            if (!Math::TryNormalize(local, offset)) {
                rig.aimOffsets.clear();
                return;
            }
            rig.aimOffsets.push_back({i, offset, shoulder || thigh});
            rotation = Math::Multiply(offset, rotation);
        }
        frames[i] = {Math::Multiply(parent.rotation, rotation), applied, share, heading};
    }
    if (settings.yawEnabled && clips && settings.turn.clip != Asset::kInvalidAssetGuid) {
        if (const auto* clip = clips(settings.turn.clip)) ApplyTurnClip(rig, settings, *clip, weight, motion);
    }
    AlignSupportHand(rig, settings, weight);
}

Entity ParentOf(IEntityManager& em, Entity e) {
    return em.IsAlive(e) && em.HasComponent<HierarchyComponent>(e)
        ? em.GetComponent<HierarchyComponent>(e).parent : kInvalidEntity;
}

#include "animation_socket_pass.inl"

// A body can have several material meshes. Evaluate its skeleton once,
// even on frames with no animation driver or no separate weapon entity.
void SyncBodyAim(IEntityManager& em, std::unordered_set<Entity>& cameraAnchors,
                   const ISceneGraph& graph, float dt, const TurnClipResolver& clips) {
    struct Source { Entity mesh; Entity camera; };
    std::vector<Source> sources;
    em.ForEach<MeshComponent>([&](Entity mesh, const MeshComponent& part) {
        const Entity camera = part.firstPersonCamera;
        if (part.firstPersonPart == FirstPersonPart::Body && em.IsAlive(camera) &&
            em.HasComponent<CameraComponent>(camera) && em.HasComponent<TransformComponent>(camera)) {
            sources.push_back({mesh, camera});
        }
    });
    struct Binding {
        Entity entity;
        Entity parent;
        Skeleton3DComponent* rig;
        Entity camera = kInvalidEntity;
        AimOffset3DComponent* settings = nullptr;
        bool graphTurn = false;
    };
    std::vector<Binding> rigs;
    em.ForEach<Skeleton3DComponent>([&](Entity e, Skeleton3DComponent& rig) {
        rig.aimOffsets.clear();
        rig.socketPose.clear();
        if (rig.enabled) rigs.push_back({e, ParentOf(em, e), &rig});
    });
    em.ForEach<AimOffset3DComponent>([&](Entity entity, AimOffset3DComponent& aim) {
        for (auto& rig : rigs) {
            if (rig.entity != aim.skeleton || rig.settings) continue;
            rig.settings = &aim;
            if (aim.enabled && IsAimOffset3DValid(aim) && IsTicking(ResolvedTickMode(graph, entity), false)) {
                rig.camera = aim.camera;
            } else {
                aim.previousCamera = kInvalidEntity;
                rig.rig = nullptr;
            }
            return;
        }
        aim.previousCamera = kInvalidEntity;
    });
    if (rigs.empty()) return;
    for (const auto& [mesh, camera] : sources) {
        Binding* match = nullptr;
        Entity node = mesh;
        for (int depth = 0; depth < kMaximumHierarchyDepth && em.IsAlive(node); ++depth) {
            for (auto& candidate : rigs) {
                if (candidate.entity == node) {
                    match = &candidate;
                    break;
                }
                if (!match && candidate.parent == node) match = &candidate;
            }
            if (match) break;
            node = ParentOf(em, node);
        }
        if (match && match->camera == kInvalidEntity) match->camera = camera;
    }

    // PoseDrive and other external graph players own their active turn,
    // including its outgoing blend. Never layer the same take on top of itself.
    if (std::any_of(rigs.begin(), rigs.end(), [](const Binding& b) {
            return b.rig && b.settings && b.settings->yawEnabled && b.settings->turnInPlace;
        })) {
        em.ForEach<AnimationGraphComponent>([&](Entity driver, const AnimationGraphComponent& tree) {
            if (tree.nodeStates.empty()) return;
            const auto mixer = em.HasComponent<AnimationDriverComponent>(driver)
                ? em.GetComponent<AnimationDriverComponent>(driver) : AnimationDriverComponent{};
            if (!mixer.active) return;
            const Entity target = em.IsAlive(mixer.target) ? mixer.target : ParentOf(em, driver);
            if (!em.IsAlive(target)) return;
            for (auto& binding : rigs) {
                if (!binding.rig || !binding.settings || !binding.settings->yawEnabled) continue;
                const auto ids = binding.settings->TurnClips();
                const auto assigned = [&](Asset::AssetGuid id) {
                    return id != Asset::kInvalidAssetGuid && std::find(ids.begin(), ids.end(), id) != ids.end();
                };
                const bool playing = std::any_of(tree.nodeStates.begin(), tree.nodeStates.end(),
                    [&](const auto& state) {
                        return (state.externalStarted && assigned(state.externalClip)) ||
                            (state.externalFadeSeconds > state.externalFadeElapsedSeconds &&
                             assigned(state.externalFromClip));
                    });
                if (!playing) continue;
                Entity node = binding.entity;
                for (int depth = 0; depth < kMaximumHierarchyDepth && em.IsAlive(node); ++depth) {
                    if (node == target) {
                        binding.graphTurn = true;
                        break;
                    }
                    node = ParentOf(em, node);
                }
            }
        });
    }

    // Existing FPS bindings keep the authored grip and original unrestricted response.
    AimOffset3DComponent legacy;
    legacy.weaponAlignment = legacy.leftHandIK = false;
    for (auto& binding : rigs) {
        auto* aim = binding.settings;
        const auto camera = binding.camera;
        if (!binding.rig || !em.IsAlive(camera) || !em.HasComponent<CameraComponent>(camera) ||
            !em.HasComponent<TransformComponent>(camera)) {
            if (aim) aim->previousCamera = kInvalidEntity;
            continue;
        }
        Entity node = camera;
        // Do not feed a head attachment's presentation pitch back into its own view.
        for (int depth = 0; depth < kMaximumHierarchyDepth && em.IsAlive(node); ++depth) {
            if (em.HasComponent<BoneAttachment3DComponent>(node)) cameraAnchors.insert(node);
            node = ParentOf(em, node);
        }
        Math::Quaternion world, view;
        const auto model = ComposeSceneObjectWorldFrame(em, binding.entity);
        if (Math::TryNormalize(model.rotation, world) &&
            Math::TryNormalize(ComposeSceneObjectWorldFrame(em, camera).rotation, view)) {
            const auto forward = Math::RotateVector(view, {0.F, 0.F, -1.F});
            float pitch = std::asin(std::clamp(forward.y, -1.F, 1.F));
            YawPose yaw;
            if (aim) {
                yaw = AdvanceYaw(*aim, model, view, dt,
                    aim->previousCamera != camera || aim->previousSkeleton != binding.entity,
                    binding.graphTurn, *binding.rig, clips);
                constexpr float radians = std::numbers::pi_v<float> / 180.F;
                const auto clampPitch = [&](float v) {
                    return std::clamp(v, -aim->pitchDown * radians, aim->pitchUp * radians);
                };
                pitch = clampPitch(pitch);
                if (aim->previousCamera == camera && aim->previousSkeleton == binding.entity &&
                    aim->smoothSeconds > 0.F && dt >= 0.F && std::isfinite(dt)) {
                    const float alpha = -std::expm1(-dt / aim->smoothSeconds);
                    pitch = clampPitch(std::lerp(aim->filteredPitch, pitch, alpha));
                }
                aim->previousCamera = camera;
                aim->previousSkeleton = binding.entity;
                aim->filteredPitch = pitch;
            }
            TurnMotion motion;
            BuildAimOffsets(*binding.rig, world, view, aim ? *aim : legacy, pitch, yaw, clips, motion);
            if (aim) AdaptTurnStance(*binding.rig, *aim, model, yaw, motion);
        }
    }
}

} // namespace

BoneAttachmentPassReport SyncBoneAttachment3DObjects(IEntityManager& entityManager,
                                                           const ISceneGraph& sceneGraph, float deltaSeconds,
                                                           const TurnClipResolver& clips) {
    BoneAttachmentPassReport report{};
    std::unordered_set<Entity> cameraAnchors;
    SyncBodyAim(entityManager, cameraAnchors, sceneGraph, deltaSeconds, clips);
    SyncAnimationSockets(report, entityManager, sceneGraph, deltaSeconds, clips);

    // Collected and ordered rather than iterated in place: two attachments can hang off one object,
    // and an author orders them the same way they order every other scene system - physicsPriority -
    // instead of archetype storage order deciding it. Ties keep that storage order (stable_sort).
    std::vector<std::pair<std::int32_t, Entity>> ordered;
    entityManager.ForEach<BoneAttachment3DComponent>(
        [&ordered, &sceneGraph, &entityManager](const Entity entity, BoneAttachment3DComponent&) {
            if (!IsTicking(ResolvedTickMode(sceneGraph, entity), /*simulationPaused=*/false)) {
                return;
            }
            const std::int32_t priority =
                entityManager.HasComponent<ProcessComponent>(entity)
                    ? entityManager.GetComponent<ProcessComponent>(entity).physicsPriority
                    : 0;
            ordered.emplace_back(priority, entity);
        });
    if (ordered.empty()) {
        return report;
    }
    std::stable_sort(ordered.begin(), ordered.end(),
                     [](const auto& left, const auto& right) { return left.first < right.first; });

    // The world frame of an entity as the scene graph will compose it, from the local transforms: see
    // ComposeSceneObjectWorldFrame(), which the IK pass composes by as well.
    const auto worldFrameOf = [&entityManager](Entity entity) {
        return ComposeSceneObjectWorldFrame(entityManager, entity);
    };
    const auto depthOf = [&entityManager](Entity entity) {
        int depth = 0;
        for (; depth < kMaximumHierarchyDepth && entity != kInvalidEntity && entityManager.IsAlive(entity);
             ++depth) {
            if (!entityManager.HasComponent<HierarchyComponent>(entity)) {
                break;
            }
            entity = entityManager.GetComponent<HierarchyComponent>(entity).parent;
        }
        return depth;
    };

    // Parents first: an attachment can ride another - a scope on a rifle that is itself in a hand -
    // and the inner one has to compose from the local transform the outer one wrote this pass.
    // Hierarchy depth is that order; the stable sort above keeps physicsPriority deciding between
    // attachments at the same depth.
    std::stable_sort(ordered.begin(), ordered.end(), [&depthOf](const auto& left, const auto& right) {
        return depthOf(left.second) < depthOf(right.second);
    });

    for (const auto& [priority, entity] : ordered) {
        static_cast<void>(priority);
        BoneAttachment3DComponent& attachment =
            entityManager.GetComponent<BoneAttachment3DComponent>(entity);
        ++report.considered;
        // Last frame's answer does not carry over: an attachment is on its bone this pass or it is
        // not, and `bound`/`resolvedBoneIndex` exist so an author can see which one it is.
        attachment.resolvedBoneIndex = kInvalidSkeletonBoneIndex;
        attachment.bound = false;
        if (!IsBoneAttachment3DObjectComponentResolvable(attachment) ||
            !entityManager.IsAlive(attachment.skeleton) ||
            !entityManager.HasComponent<Skeleton3DComponent>(attachment.skeleton) ||
            !entityManager.HasComponent<TransformComponent>(entity)) {
            ++report.unbound;
            continue;
        }
        const Skeleton3DComponent& skeleton =
            entityManager.GetComponent<Skeleton3DComponent>(attachment.skeleton);
        // A skeleton that is switched off is not posing anything, so nothing rides it.
        if (!skeleton.enabled) {
            ++report.unbound;
            continue;
        }
        // Index wins over name when it names a real bone - that is the pair's documented rule, and it
        // is what makes a renamed bone in a re-export observably lose a name-based attachment instead
        // of silently binding to whichever bone took the name.
        std::uint32_t boneIndex = kInvalidSkeletonBoneIndex;
        if (attachment.boneIndex != kInvalidSkeletonBoneIndex && attachment.boneIndex < skeleton.bones.size()) {
            boneIndex = attachment.boneIndex;
        } else if (!TryFindSkeletonBoneIndex(skeleton, attachment.boneName, boneIndex)) {
            ++report.unbound;
            continue;
        }

        const ObjectWorldFrame skeletonWorld = worldFrameOf(attachment.skeleton);
        ObjectWorldFrame boneWorld{};
        const auto resolve = cameraAnchors.contains(entity) ? TryResolveSkeletonBoneWorldFrame
                                                            : TryResolvePresentedBoneWorldFrame;
        if (!resolve(skeleton, boneIndex, skeletonWorld, boneWorld)) {
            ++report.unbound;
            continue;
        }
        const ObjectWorldFrame attachmentWorld =
            ComposeBoneAttachmentWorldFrame(boneWorld, attachment.localPosition, attachment.localRotation,
                                               attachment.localScale);

        TransformComponent& local = entityManager.GetComponent<TransformComponent>(entity);
        const Entity parent = entityManager.HasComponent<HierarchyComponent>(entity)
                                     ? entityManager.GetComponent<HierarchyComponent>(entity).parent
                                     : kInvalidEntity;
        // A top-level attachment ignores its parent's transform - its local values ARE its world
        // values - so it is written in world units deliberately, exactly as propagation reads them.
        const bool composesFromParent =
            parent != kInvalidEntity && !local.topLevel &&
            entityManager.HasComponent<TransformComponent>(parent);
        Math::Vector3 localPosition = attachmentWorld.position;
        Math::Quaternion localRotation = attachmentWorld.rotation;
        Math::Vector3 localScale = attachmentWorld.scale;
        if (composesFromParent &&
            !TryMakeBoneAttachmentLocalTransform(attachmentWorld, worldFrameOf(parent), localPosition,
                                                    localRotation, localScale)) {
            ++report.unbound;
            continue;
        }
        Math::Quaternion normalized{};
        if (!Math::TryNormalize(localRotation, normalized)) {
            ++report.unbound;
            continue;
        }

        local.localPosition = localPosition;
        local.localRotation = normalized;
        // The stored angles described the rotation the object had before this write. Refreshing them
        // the way the animation write path does keeps an Inspector in Euler mode showing the pose the
        // bone is in instead of snapping the attachment back on the next edit.
        Math::Vector3 euler{};
        if (Math::TryToEulerOrdered(normalized, local.eulerOrder, euler)) {
            local.localEulerRadians = euler;
        }
        local.localScale = localScale;
        if (entityManager.HasComponent<WorldTransformComponent>(entity)) {
            entityManager.GetComponent<WorldTransformComponent>(entity).dirty = true;
        }
        attachment.resolvedBoneIndex = boneIndex;
        attachment.bound = true;
        ++report.bound;
    }
    return report;
}


Entity ResolveAnimationDriverSkeleton(IEntityManager& em, ISceneGraph& graph, Entity driver, Entity target) {
    if (!em.IsAlive(target)) {
        target = em.HasComponent<HierarchyComponent>(driver)
            ? em.GetComponent<HierarchyComponent>(driver).parent : kInvalidEntity;
    }
    if (!em.IsAlive(target)) return kInvalidEntity;
    std::vector<Entity> queue{target};
    std::unordered_set<Entity> visited;
    for (std::size_t i = 0; i < queue.size() && i < 4096U; ++i) {
        const Entity current = queue[i];
        if (!em.IsAlive(current) || !visited.insert(current).second) continue;
        if (em.HasComponent<Skeleton3DComponent>(current)) return current;
        const auto children = graph.GetCachedChildren(em, current);
        queue.insert(queue.end(), children.begin(), children.end());
    }
    return kInvalidEntity;
}

} // namespace AE::Scene
