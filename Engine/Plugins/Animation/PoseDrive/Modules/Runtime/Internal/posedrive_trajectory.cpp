// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_trajectory.h"

#include <cmath>

namespace AE::PoseDrive {

namespace {

constexpr float kEpsilon = 1.0e-4F;

[[nodiscard]] bool Finite(const PlanarVector& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.z);
}

[[nodiscard]] float Length(const PlanarVector& v) noexcept {
    return std::sqrt(v.x * v.x + v.z * v.z);
}

} // namespace

TrajectoryPoint PredictTrajectory(const TrajectoryInput& input, const float seconds) noexcept {
    if (!Finite(input.currentVelocity) || !Finite(input.desiredVelocity) || !Finite(input.desiredFacing) ||
        !std::isfinite(input.halflifeSeconds) || !std::isfinite(seconds)) {
        return TrajectoryPoint{};
    }
    TrajectoryPoint point;
    if (seconds <= 0.0F) {
        point.position = PlanarVector{input.currentVelocity.x * seconds, input.currentVelocity.z * seconds};
        return point;
    }
    // How much of the way to what is wanted is left after `seconds`, and the metres the velocity travels meanwhile.
    float remaining = 0.0F;
    float travelled = 0.0F;
    if (input.halflifeSeconds > kEpsilon) {
        const float rate = 0.69314718F / input.halflifeSeconds;
        remaining = std::exp(-rate * seconds);
        travelled = (1.0F - remaining) / rate;
    }
    const PlanarVector& wanted = input.desiredVelocity;
    const PlanarVector delta{input.currentVelocity.x - wanted.x, input.currentVelocity.z - wanted.z};
    point.position = PlanarVector{wanted.x * seconds + delta.x * travelled, wanted.z * seconds + delta.z * travelled};

    PlanarVector toward = input.desiredFacing;
    if (Length(toward) <= kEpsilon) {
        toward = Length(wanted) > kEpsilon ? wanted : PlanarVector{0.0F, 1.0F};
    }
    const float turn = std::atan2(toward.x, toward.z) * (1.0F - remaining);
    point.facing = PlanarVector{std::sin(turn), std::cos(turn)};
    return point;
}

} // namespace AE::PoseDrive
