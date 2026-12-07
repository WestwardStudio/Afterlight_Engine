// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_feature_vector.h"

#include "posedrive_clip_markers.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <unordered_map>

namespace AE::PoseDrive {

namespace {
constexpr float kMinimumForwardLength = 1.0e-4F;
} // namespace

bool ResolveRig(const PoseClip& clip, const PoseSchema& schema, const CompiledSchema& compiled,
                              ClipRig& out, std::string& problem) {
    std::unordered_map<std::string_view, std::uint32_t> boneByName;
    const std::vector<ClipBone>& bones = clip.Bones();
    for (std::uint32_t i = 0U; i < bones.size(); ++i) {
        boneByName.emplace(bones[i].name, i);
    }
    const auto root = boneByName.find(schema.rootJoint);
    if (root == boneByName.end()) {
        problem = "The clip's skeleton has no joint named \"" + schema.rootJoint + "\".";
        return false;
    }
    out.rootBone = root->second;
    out.jointBones.clear();
    for (const std::string& joint : compiled.joints) {
        const auto found = boneByName.find(joint);
        if (found == boneByName.end()) {
            problem = "The clip's skeleton has no joint named \"" + joint + "\".";
            return false;
        }
        out.jointBones.push_back(found->second);
    }
    return true;
}

/// How many samples a clip gives at `rate`: a looping clip's end is its start, so that sample is not repeated.
std::uint32_t SampleCountFor(const double duration, const float rate, const bool looping) noexcept {
    const double scaled = duration * static_cast<double>(rate);
    if (looping) {
        return static_cast<std::uint32_t>(std::max(1.0, std::round(scaled)));
    }
    return static_cast<std::uint32_t>(std::floor(scaled + 1.0e-4)) + 1U;
}

/// The skeleton posed at `time`, each bone in the clip's space. False when the clip cannot be sampled.
bool PoseSkeleton(const PoseClip& clip, const double time, const bool looping, std::vector<LocalTransform>& local,
                  std::vector<WorldBone>& world) {
    if (!clip.SampleLocal(time, looping, local)) {
        return false;
    }
    const std::vector<ClipBone>& bones = clip.Bones();
    if (local.size() != bones.size()) {
        return false;
    }
    world.resize(bones.size());
    for (std::size_t i = 0U; i < bones.size(); ++i) {
        const LocalTransform& pose = local[i];
        if (bones[i].parent < 0) {
            world[i] = WorldBone{pose.position, pose.rotation, Scale3{pose.scale.x, pose.scale.y, pose.scale.z}};
            continue;
        }
        const WorldBone& parent = world[static_cast<std::size_t>(bones[i].parent)];
        const Math::Vector3 scaled{pose.position.x * parent.scale.x, pose.position.y * parent.scale.y,
                                   pose.position.z * parent.scale.z};
        const Math::Vector3 offset = Math::RotateVector(parent.rotation, scaled);
        world[i] = WorldBone{Math::Vector3{parent.position.x + offset.x, parent.position.y + offset.y,
                                           parent.position.z + offset.z},
                             Math::Multiply(parent.rotation, pose.rotation),
                             Scale3{parent.scale.x * pose.scale.x, parent.scale.y * pose.scale.y,
                                    parent.scale.z * pose.scale.z}};
    }
    return true;
}


Native::ClipSamples SampledClip::View(const bool looping) const noexcept {
    Native::ClipSamples view;
    view.sampleCount = sampleCount;
    view.jointCount = jointCount;
    view.looping = looping;
    view.rootPosition = rootPosition;
    view.rootForward = rootForward;
    view.jointPosition = jointPosition;
    view.jointRotation = jointRotation;
    view.signalCount = signalCount;
    view.signals = signals;
    return view;
}

SampleOutcome SampleClip(const PoseClip& clip, const PoseSchema& schema, const CompiledSchema& compiled, const ClipRig& rig,
                         const bool looping, const std::uint32_t count, std::vector<WorldBone>& world, SampledClip& out,
                         const double speed) {
    out = SampledClip{};
    out.sampleCount = count;
    out.jointCount = static_cast<std::uint32_t>(rig.jointBones.size());
    const bool needsRotation = std::any_of(compiled.blocks.begin(), compiled.blocks.end(),
                                           [](const FeatureBlock& block) { return ChannelKindReadsOrientation(block.kind); });
    out.rootPosition.reserve(static_cast<std::size_t>(count) * 3U);
    out.rootForward.reserve(static_cast<std::size_t>(count) * 2U);
    out.jointPosition.reserve(static_cast<std::size_t>(count) * rig.jointBones.size() * 3U);
    if (needsRotation) {
        out.jointRotation.reserve(static_cast<std::size_t>(count) * rig.jointBones.size() * 4U);
    }
    std::vector<LocalTransform> local;
    float lastX = 0.0F;
    float lastZ = 1.0F;
    for (std::uint32_t i = 0U; i < count; ++i) {
        const double time = static_cast<double>(i) / static_cast<double>(schema.sampleRate) * speed;
        if (!PoseSkeleton(clip, time, looping, local, world)) {
            return {false, "The clip could not be sampled."};
        }
        const WorldBone& root = world[rig.rootBone];
        const Math::Vector3 facing = Math::RotateVector(root.rotation, schema.forwardAxis);
        if (!Math::IsFinite(root.position) || !Math::IsFinite(facing)) {
            return {false, "The clip poses the root at a non-finite value."};
        }
        const float length = std::sqrt(facing.x * facing.x + facing.z * facing.z);
        if (length >= kMinimumForwardLength) {
            lastX = facing.x / length;
            lastZ = facing.z / length;
        }
        out.rootPosition.insert(out.rootPosition.end(), {root.position.x, root.position.y, root.position.z});
        out.rootForward.insert(out.rootForward.end(), {lastX, lastZ});
        for (const std::uint32_t bone : rig.jointBones) {
            const Math::Vector3& at = world[bone].position;
            out.jointPosition.insert(out.jointPosition.end(), {at.x, at.y, at.z});
            if (needsRotation) {
                Math::Quaternion q = world[bone].rotation;
                const float magnitude = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
                if (!std::isfinite(magnitude) || magnitude < 1.0e-6F) {
                    return {false, "The clip poses a joint with a rotation that cannot be normalized."};
                }
                q = Math::Quaternion{q.x / magnitude, q.y / magnitude, q.z / magnitude, q.w / magnitude};
                out.jointRotation.insert(out.jointRotation.end(), {q.x, q.y, q.z, q.w});
            }
        }
    }
    out.signalCount = static_cast<std::uint32_t>(compiled.signals.size());
    if (std::string problem; !ComputeSignals(clip, compiled, schema.sampleRate, looping, count, speed, out.signals, problem)) {
        return {false, problem};
    }
    return {};
}

} // namespace AE::PoseDrive
