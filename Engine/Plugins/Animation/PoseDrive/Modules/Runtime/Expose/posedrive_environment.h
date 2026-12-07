// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_math.h"

#include <cstdint>
#include <functional>
#include <span>
#include <string_view>

namespace AE::PoseDrive {

// What is around the character, found with a handful of rays: how high it is above the ground and how steep that
// ground is, how far a wall stands ahead and how tall it is, how much room there is overhead, and how far the ground
// drops a step ahead. They are the numbers a vault, a mantle, a slide under something or a step down needs to be
// told apart from plain walking; a movement category reads them like any other number (`param.env.wallDistance=0..1`).
// The world is +Y up. The probe does not know the engine: it is given a function that casts a ray.

struct ProbeHit final {
    float distance = 0.0F;
    Math::Vector3 point;
    /// Unit vector out of the surface.
    Math::Vector3 normal;
};

/// Casts a ray (unit direction) up to `maxDistance` against the world; false when it hits nothing.
using ProbeRayFn = std::function<bool(const Math::Vector3& origin, const Math::Vector3& direction, float maxDistance,
                                      ProbeHit& hit)>;

struct ProbeSettings final {
    /// Metres the rays start above the feet, so a step or a slope under the feet is still found.
    float stepUp = 0.5F;
    /// How far below the feet the ground is looked for.
    float groundRange = 3.0F;
    /// Height of the forward ray (a wall is what stands at this height).
    float waistHeight = 0.9F;
    float wallRange = 2.0F;
    /// The tallest obstacle measured; taller reads as this.
    float maxObstacleHeight = 2.5F;
    float ceilingRange = 3.0F;
    /// How far ahead the ground is checked for a drop.
    float ledgeDistance = 0.6F;
    float ledgeRange = 3.0F;
    /// How far to each side a wall is looked for (wall run, wall slide, squeezing along a wall).
    float sideRange = 1.5F;
    [[nodiscard]] bool operator==(const ProbeSettings&) const noexcept = default;
};

struct EnvironmentSample final {
    /// Metres from the feet to the ground below (negative: the ground is above the feet, a step up). `groundRange`
    /// when there is none.
    float groundHeight = 0.0F;
    /// Degrees of the ground's slope (0 flat); 0 when there is no ground.
    float slopeDegrees = 0.0F;
    /// Metres to the wall ahead at waist height; `wallRange` when there is none.
    float wallDistance = 0.0F;
    /// Height above the feet of the top of what stands ahead: 0 when nothing does, `maxObstacleHeight` when it is
    /// taller (at least that).
    float obstacleHeight = 0.0F;
    /// Metres from the feet to the ceiling; `ceilingRange` when there is none.
    float headClearance = 0.0F;
    /// Metres the ground falls away a step ahead (0 level, negative: it rises); `ledgeRange` when there is none.
    float dropAhead = 0.0F;
    /// Metres to a wall at waist height to the character's left / right; `sideRange` when there is none.
    float wallLeft = 0.0F;
    float wallRight = 0.0F;
};

/// The environment around a character standing at `position` (its feet, world space) and facing `headingRadians`
/// (yaw: 0 along +Z, positive toward +X).
[[nodiscard]] EnvironmentSample ProbeEnvironment(const Math::Vector3& position, float headingRadians,
                                                 const ProbeSettings& settings, const ProbeRayFn& cast);

/// A sample's number by the name a category uses: env.groundHeight, env.slope, env.wallDistance, env.obstacleHeight,
/// env.headClearance, env.dropAhead, env.wallLeft, env.wallRight. False for any other name.
[[nodiscard]] bool EnvironmentValue(const EnvironmentSample& sample, std::string_view name, double& out) noexcept;

/// Every environment number, by the name a category uses.
[[nodiscard]] std::span<const std::string_view> EnvironmentNames() noexcept;

/// Whether `name` is one of the environment numbers.
[[nodiscard]] bool IsEnvironmentName(std::string_view name) noexcept;

} // namespace AE::PoseDrive
