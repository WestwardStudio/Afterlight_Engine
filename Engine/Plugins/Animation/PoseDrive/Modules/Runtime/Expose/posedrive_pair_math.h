// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_math.h"

#include <span>
#include <utility>

namespace AE::PoseDrive {

// The math two characters need to act together: where an anchor is, where a clip has to be put so its anchor lands on
// another, how well a set of contact points line up and how to spread the last bit of error over the clip. It works on
// planar poses: a position (+Y is up, the height is carried along) and a yaw (0 along +Z, positive toward +X), the same
// convention as the obstacle shape, because characters stand and turn on the ground. It knows nothing of clips,
// skeletons or the engine.

/// A place and a facing on the ground.
struct PlanarPose final {
    Math::Vector3 position;
    float yaw = 0.0F;
    [[nodiscard]] bool operator==(const PlanarPose&) const noexcept = default;
};

/// An angle brought into (-pi, pi].
[[nodiscard]] float WrapAngle(float radians) noexcept;

/// `local` (given in the frame of `frame`) in the world: the frame's position plus the local position turned by its yaw,
/// and the yaws added.
[[nodiscard]] PlanarPose Compose(const PlanarPose& frame, const PlanarPose& local) noexcept;
/// The pose that undoes `pose`: `Compose(pose, Inverse(pose))` is the origin.
[[nodiscard]] PlanarPose Inverse(const PlanarPose& pose) noexcept;
/// `target` as seen from `from`: `Compose(from, Relative(from, target))` is `target`.
[[nodiscard]] PlanarPose Relative(const PlanarPose& from, const PlanarPose& target) noexcept;
/// A point given in the frame of `frame`, in the world.
[[nodiscard]] Math::Vector3 TransformPoint(const PlanarPose& frame, const Math::Vector3& local) noexcept;

/// Where the root of a clip has to be so that the clip's own anchor (given in the clip's root frame) lands on
/// `worldAnchor`: the root such that `Compose(root, clipAnchor)` is `worldAnchor`.
[[nodiscard]] PlanarPose PlaceByAnchor(const PlanarPose& worldAnchor, const PlanarPose& clipAnchor) noexcept;

/// How far two poses are apart: metres on the ground, metres of height, and the turn in radians (always 0 to pi).
struct PoseGap final {
    float ground = 0.0F;
    float height = 0.0F;
    float turn = 0.0F;
};
[[nodiscard]] PoseGap Gap(const PlanarPose& a, const PlanarPose& b) noexcept;
/// Whether all three parts of the gap are within the limits (each limit is non-negative).
[[nodiscard]] bool WithinGap(const PoseGap& gap, float groundLimit, float heightLimit, float turnLimit) noexcept;

/// Two points that should touch: where they are on one character (in the frame being moved) and where they should be.
struct ContactPair final {
    Math::Vector3 source;
    Math::Vector3 target;
    float weight = 1.0F;
};

struct ContactFit final {
    /// False when there was nothing to fit (no pair with a positive finite weight, or a non-finite point).
    bool ok = false;
    /// The pose that carries the sources best onto the targets (least squares on the ground; the height is the mean).
    PlanarPose pose;
    /// With a single point, or points all on one spot, the turn cannot be known and is left at 0.
    bool turnKnown = false;
    /// The weighted root mean square distance left between `Compose(pose, source)` and the target, in metres.
    float residual = 0.0F;
};
[[nodiscard]] ContactFit FitContacts(std::span<const ContactPair> pairs) noexcept;

/// How much of a correction is applied at `progress` (0 to 1 through the clip): nothing before `from`, all of it from
/// `to` on, and a smooth ramp between. `from` must be below `to`; both are clamped into 0 to 1.
[[nodiscard]] float CorrectionWeight(float progress, float from, float to) noexcept;
/// What has to be added to a pose that is at `from` to bring it to `to`: the offset of the positions and the shortest
/// turn.
[[nodiscard]] PlanarPose CorrectionBetween(const PlanarPose& from, const PlanarPose& to) noexcept;
/// `pose` moved by `weight` of `correction` (weight 0 leaves it, 1 applies it all).
[[nodiscard]] PlanarPose ApplyCorrection(const PlanarPose& pose, const PlanarPose& correction, float weight) noexcept;

} // namespace AE::PoseDrive
