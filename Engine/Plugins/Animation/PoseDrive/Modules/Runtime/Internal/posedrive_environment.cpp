// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_environment.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace AE::PoseDrive {

namespace {

constexpr float kSlopeDegreesPerRadian = 180.0F / std::numbers::pi_v<float>;

[[nodiscard]] Math::Vector3 Offset(const Math::Vector3& origin, const float x, const float y, const float z) noexcept {
    return Math::Vector3{origin.x + x, origin.y + y, origin.z + z};
}

} // namespace

EnvironmentSample ProbeEnvironment(const Math::Vector3& position, const float headingRadians, const ProbeSettings& settings,
                                   const ProbeRayFn& cast) {
    EnvironmentSample sample;
    sample.groundHeight = settings.groundRange;
    sample.wallDistance = settings.wallRange;
    sample.headClearance = settings.ceilingRange;
    sample.dropAhead = settings.ledgeRange;
    sample.wallLeft = settings.sideRange;
    sample.wallRight = settings.sideRange;
    if (!cast || !std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z) ||
        !std::isfinite(headingRadians)) {
        return sample;
    }
    const float forwardX = std::sin(headingRadians);
    const float forwardZ = std::cos(headingRadians);
    const Math::Vector3 down{0.0F, -1.0F, 0.0F};
    const Math::Vector3 up{0.0F, 1.0F, 0.0F};
    const Math::Vector3 forward{forwardX, 0.0F, forwardZ};
    ProbeHit hit;

    if (cast(Offset(position, 0.0F, settings.stepUp, 0.0F), down, settings.stepUp + settings.groundRange, hit)) {
        sample.groundHeight = hit.distance - settings.stepUp;
        sample.slopeDegrees = std::acos(std::clamp(hit.normal.y, -1.0F, 1.0F)) * kSlopeDegreesPerRadian;
    }

    if (cast(Offset(position, 0.0F, settings.waistHeight, 0.0F), forward, settings.wallRange, hit)) {
        sample.wallDistance = hit.distance;
        // A wall is a surface that faces the character more than it faces up; a ramp is not an obstacle.
        if (std::fabs(hit.normal.y) < 0.5F) {
            const float top = settings.maxObstacleHeight;
            ProbeHit topHit;
            const Math::Vector3 above = Offset(hit.point, forwardX * 0.05F, top - (hit.point.y - position.y), forwardZ * 0.05F);
            if (cast(above, down, top + settings.stepUp, topHit)) {
                sample.obstacleHeight = std::clamp(top - topHit.distance, 0.0F, top);
            } else {
                sample.obstacleHeight = top;
            }
        }
    }

    if (cast(Offset(position, 0.0F, 0.1F, 0.0F), up, settings.ceilingRange, hit)) {
        sample.headClearance = hit.distance + 0.1F;
    }

    if (cast(Offset(position, forwardX * settings.ledgeDistance, settings.stepUp, forwardZ * settings.ledgeDistance), down,
             settings.stepUp + settings.ledgeRange, hit)) {
        sample.dropAhead = hit.distance - settings.stepUp;
    }

    // Left is the heading turned a quarter toward -X when facing +Z; a side wall is a steep surface, like the front one.
    const Math::Vector3 right{forwardZ, 0.0F, -forwardX};
    const Math::Vector3 left{-forwardZ, 0.0F, forwardX};
    const Math::Vector3 waist = Offset(position, 0.0F, settings.waistHeight, 0.0F);
    if (cast(waist, left, settings.sideRange, hit) && std::fabs(hit.normal.y) < 0.5F) {
        sample.wallLeft = hit.distance;
    }
    if (cast(waist, right, settings.sideRange, hit) && std::fabs(hit.normal.y) < 0.5F) {
        sample.wallRight = hit.distance;
    }
    return sample;
}

bool EnvironmentValue(const EnvironmentSample& sample, const std::string_view name, double& out) noexcept {
    if (name == "env.groundHeight") {
        out = sample.groundHeight;
    } else if (name == "env.slope") {
        out = sample.slopeDegrees;
    } else if (name == "env.wallDistance") {
        out = sample.wallDistance;
    } else if (name == "env.obstacleHeight") {
        out = sample.obstacleHeight;
    } else if (name == "env.headClearance") {
        out = sample.headClearance;
    } else if (name == "env.dropAhead") {
        out = sample.dropAhead;
    } else if (name == "env.wallLeft") {
        out = sample.wallLeft;
    } else if (name == "env.wallRight") {
        out = sample.wallRight;
    } else {
        return false;
    }
    return true;
}

std::span<const std::string_view> EnvironmentNames() noexcept {
    static constexpr std::array<std::string_view, 8> kNames{"env.groundHeight", "env.slope",        "env.wallDistance", "env.obstacleHeight",
                                                            "env.headClearance", "env.dropAhead",   "env.wallLeft",     "env.wallRight"};
    return kNames;
}

bool IsEnvironmentName(const std::string_view name) noexcept {
    double ignored = 0.0;
    return EnvironmentValue(EnvironmentSample{}, name, ignored);
}

} // namespace AE::PoseDrive
