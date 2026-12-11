// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include "ae_viewport.h"
#include "posedrive_feature_vector.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>
#include <optional>
#include <vector>

namespace AE::PoseDrive {

struct PreviewTrajectorySample final {
    double offset = 0.0;
    float x = 0.0F;
    float z = 0.0F;
    bool position = false;
    std::optional<std::array<float, 2>> facing;
};

[[nodiscard]] inline std::vector<AeViewLine> DrawPreviewTrajectory(
    const std::vector<PreviewTrajectorySample>& samples, const float columnX = 0.0F,
    const std::optional<std::array<float, 3>> overrideColour = std::nullopt) {
    constexpr float kHeight = 0.045F;
    constexpr int kMarkerSides = 10;
    constexpr std::size_t kMaxLines = 16384U;
    constexpr float kRadius = 0.055F;
    using Colour = std::array<float, 3>;
    constexpr Colour kPast{0.25F, 0.73F, 1.0F};
    constexpr Colour kFuture{1.0F, 0.55F, 0.15F};
    constexpr Colour kPresent{0.95F, 0.95F, 1.0F};
    std::vector<AeViewLine> lines;
    const auto line = [&](const float ax, const float az, const float bx, const float bz, const Colour& c, const float px) {
        const auto& tint = overrideColour ? *overrideColour : c;
        if (lines.size() < kMaxLines && std::hypot(ax - bx, az - bz) > 1.0e-5F) {
            lines.push_back({{ax + columnX, kHeight, az}, {bx + columnX, kHeight, bz}, {tint[0], tint[1], tint[2]}, px});
        }
    };
    const PreviewTrajectorySample* previous = nullptr;
    for (const auto& point : samples) {
        const auto [time, x, z, position, facing] = point;
        const Colour& colour = time < 0.0 ? kPast : time > 0.0 ? kFuture : kPresent;
        if (position) {
            if (previous) {
                line(previous->x, previous->z, x, z, time <= 0.0 ? kPast : kFuture, 3.0F);
            }
            for (int i = 0; i < kMarkerSides; ++i) {
                constexpr float kStep = 2.0F * std::numbers::pi_v<float> / kMarkerSides;
                const float a = kStep * i;
                const float b = kStep * (i + 1);
                line(x + kRadius * std::cos(a), z + kRadius * std::sin(a),
                     x + kRadius * std::cos(b), z + kRadius * std::sin(b), colour, 2.5F);
            }
            previous = &point;
        }
        if (facing) {
            const auto [dx, dz] = *facing;
            constexpr float reach = 0.26F;
            constexpr float head = 0.08F;
            constexpr float wing = 0.045F;
            const float tx = x + reach * dx;
            const float tz = z + reach * dz;
            line(x, z, tx, tz, colour, 2.5F);
            line(tx, tz, tx - head * dx - wing * dz, tz - head * dz + wing * dx, colour, 2.5F);
            line(tx, tz, tx - head * dx + wing * dz, tz - head * dz - wing * dx, colour, 2.5F);
        }
    }
    return lines;
}

[[nodiscard]] inline std::vector<AeViewLine> PreviewTrajectory(
    const PoseClip& clip, const PoseSchema& schema, const double time, const bool looping,
    const float columnX = 0.0F, const bool mirrorX = false, const bool mirrorZ = false) {
    if (!std::isfinite(time)) return {};
    std::map<float, unsigned> offsets;
    constexpr unsigned kPosition = 1U;
    constexpr unsigned kFacing = 2U;
    for (const auto& channel : schema.channels) {
        const auto flag = channel.kind == ChannelKind::TrajectoryPosition ? kPosition :
                          channel.kind == ChannelKind::TrajectoryFacing ? kFacing : 0U;
        if (!flag) continue;
        for (const float offset : channel.offsetsSeconds) {
            if (std::isfinite(offset)) offsets[offset] |= flag;
        }
        if (flag == kPosition && std::ranges::any_of(channel.offsetsSeconds, [](float x) { return std::isfinite(x); })) {
            offsets[0.0F] |= kPosition;
        }
    }
    if (offsets.empty()) return {};
    const auto& bones = clip.Bones();
    const auto root = std::ranges::find(bones, schema.rootJoint, &ClipBone::name);
    const auto base = std::ranges::find_if(bones, [](const ClipBone& b) { return b.parent < 0; });
    if (root == bones.end() || base == bones.end()) return {};
    const auto rootIndex = static_cast<std::size_t>(root - bones.begin());
    const auto baseIndex = static_cast<std::size_t>(base - bones.begin());
    const double duration = clip.Duration();
    std::vector<LocalTransform> local;
    std::vector<WorldBone> world;
    if (!PoseSkeleton(clip, time, looping, local, world) || std::max(rootIndex, baseIndex) >= world.size()) return {};
    // Match the in-place skeleton's ground origin, even if the schema root is a child of the clip root.
    const auto origin = world[baseIndex].position;
    const double currentCycle = looping && duration > 0.0 ? std::floor(time / duration) : 0.0;
    Math::Vector3 cycleDelta{};
    if (looping && std::isfinite(duration) && duration > 0.0 &&
        PoseSkeleton(clip, 0.0, false, local, world) && rootIndex < world.size()) {
        const auto start = world[rootIndex].position;
        if (PoseSkeleton(clip, duration, false, local, world) && rootIndex < world.size()) {
            const auto end = world[rootIndex].position;
            cycleDelta = {end.x - start.x, end.y - start.y, end.z - start.z};
        }
    }
    std::vector<PreviewTrajectorySample> samples;
    samples.reserve(offsets.size());
    for (const auto& [offset, flags] : offsets) {
        const double sampleTime = time + offset;
        if (!PoseSkeleton(clip, sampleTime, looping, local, world) || rootIndex >= world.size()) continue;
        const float cycles = looping && duration > 0.0 ? static_cast<float>(std::floor(sampleTime / duration) - currentCycle) : 0.0F;
        const auto& bone = world[rootIndex];
        const float x = (bone.position.x - origin.x + cycles * cycleDelta.x) * (mirrorX ? -1.0F : 1.0F);
        const float z = (bone.position.z - origin.z + cycles * cycleDelta.z) * (mirrorZ ? -1.0F : 1.0F);
        if (!std::isfinite(x) || !std::isfinite(z)) continue;
        PreviewTrajectorySample point{offset, x, z, (flags & kPosition) != 0U, std::nullopt};
        if (flags & kFacing) {
            const auto direction = Math::RotateVector(bone.rotation, schema.forwardAxis);
            const float length = std::hypot(direction.x, direction.z);
            if (std::isfinite(length) && length > 1.0e-5F) {
                point.facing = std::array{direction.x / length * (mirrorX ? -1.0F : 1.0F),
                                          direction.z / length * (mirrorZ ? -1.0F : 1.0F)};
            }
        }
        samples.push_back(point);
    }
    return DrawPreviewTrajectory(samples, columnX);
}

} // namespace AE::PoseDrive
