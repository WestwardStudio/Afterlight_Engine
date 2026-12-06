// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_environment.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace AE::PoseDrive {

// What the thing in front of a character measures: how far, how high, how deep and how wide it is, how much room there
// is above it and what lies behind it; and, when the ground itself ends, how far the gap is, how wide and how deep.
// These are the numbers a traversal (vault, mantle, climb, crawl, step over, gap crossing) is told apart by. They are
// measured with rays like the environment probes and are plain metres: no obstacle is called "low" or "high" here, and
// no height is a preset. The world is +Y up; the probe does not know the engine, it is given a ray function.

struct ShapeSettings final {
    /// Metres above the feet at which forward rays look for the face of an obstacle (the nearest steep surface wins).
    /// Low entries find a curb, high ones find something to climb; each is checked against `maxHeight`.
    std::vector<float> faceHeights{0.15F, 0.45F, 0.9F, 1.4F, 1.9F};
    /// How far ahead the face is looked for.
    float faceRange = 2.5F;
    /// The tallest obstacle measured; one that reaches this reads as `tallerThanScan`.
    float maxHeight = 3.0F;
    /// How far behind the face the top is followed; a top that goes on past it reads as `depthUnbounded`.
    float maxDepth = 4.0F;
    /// How far to each side of the character the face is followed.
    float maxWidth = 3.0F;
    /// Metres between the columns and the side steps the top and the width are followed with.
    float step = 0.1F;
    /// How much the top may change between two columns and still be the same top.
    float topTolerance = 0.3F;
    /// How far the ground behind the obstacle is followed to see how much room there is to land.
    float landingRange = 2.0F;
    /// How much the ground may change between two columns and still count as level.
    float levelTolerance = 0.2F;
    /// How far above the top the ceiling is looked for.
    float clearanceRange = 3.0F;
    /// How far ahead the ground is followed for a gap.
    float gapRange = 6.0F;
    /// How far below the feet the ground is looked for (a gap deeper than this reads as bottomless).
    float gapDepthRange = 3.0F;
    /// How far the ground must fall below the feet to count as a gap.
    float gapMinimumDrop = 0.5F;
    /// Metres above the feet the ground rays start, so a step under the feet is still found.
    float stepUp = 0.5F;
    [[nodiscard]] bool operator==(const ShapeSettings&) const noexcept = default;
};

/// Empty when the settings can be used, otherwise what is wrong with them.
[[nodiscard]] std::string ValidateShapeSettings(const ShapeSettings& settings);

struct ObstacleShape final {
    /// A steep surface was found ahead within `faceRange`.
    bool present = false;
    /// Metres to its face (the nearest of the face rays), `faceRange` when there is none.
    float distance = 0.0F;
    /// Metres from the feet to the top of the face's first column (negative: the top is below the feet).
    float height = 0.0F;
    /// The top reaches `maxHeight` or more: `height` is only a lower bound and nothing behind it was measured.
    bool tallerThanScan = false;
    /// Metres the top goes on behind the face (within `topTolerance` of `height`).
    float depth = 0.0F;
    /// The top still went on at `maxDepth`: `depth` is only a lower bound and there is nothing to land on.
    bool depthUnbounded = false;
    /// Metres of face to the left and to the right of the character's line (the face is followed at the ray that found it).
    float leftExtent = 0.0F;
    float rightExtent = 0.0F;
    /// Their sum.
    float width = 0.0F;
    /// The face still went on at `maxWidth / 2` on at least one side: `width` is only a lower bound.
    bool widthBeyondScan = false;
    /// Metres from the top up to the ceiling above it; `clearanceRange` when there is none.
    float clearanceAbove = 0.0F;
    /// The ground behind the obstacle was found (a step down, or level with the top's foot).
    bool hasLanding = false;
    /// Metres from the feet to that ground.
    float landingHeight = 0.0F;
    /// Metres of level ground behind the obstacle, at most `landingRange`.
    float landingSpace = 0.0F;
};

struct GapShape final {
    /// The ground ends ahead within `gapRange`.
    bool present = false;
    /// Metres to the edge, `gapRange` when there is none.
    float distance = 0.0F;
    /// Metres of missing ground; with no far side it is what is left of the range.
    float width = 0.0F;
    /// Metres the ground falls below the feet at the deepest column; `gapDepthRange` when there is none at all.
    float drop = 0.0F;
    /// No ground at all within `gapDepthRange` below (a pit with no floor in reach).
    bool bottomless = false;
    /// Ground was found again beyond the gap.
    bool hasFarSide = false;
    /// Metres from the feet to the ground on the far side (negative: below the feet).
    float farHeight = 0.0F;
};

struct SurroundingShape final {
    ObstacleShape obstacle;
    GapShape gap;
};

/// The obstacle ahead of a character standing at `position` (its feet, world space) and facing `headingRadians`
/// (yaw: 0 along +Z, positive toward +X). Non-finite input or no ray function gives an empty shape.
[[nodiscard]] ObstacleShape MeasureObstacle(const Math::Vector3& position, float headingRadians, const ShapeSettings& settings,
                                            const ProbeRayFn& cast);

/// The gap in the ground ahead. Empty when there is no ground under the feet to measure from.
[[nodiscard]] GapShape MeasureGap(const Math::Vector3& position, float headingRadians, const ShapeSettings& settings,
                                  const ProbeRayFn& cast);

[[nodiscard]] SurroundingShape MeasureShape(const Math::Vector3& position, float headingRadians, const ShapeSettings& settings,
                                            const ProbeRayFn& cast);

/// A shape's number by the name a rule uses: obstacle.present (0 or 1), obstacle.distance, obstacle.height,
/// obstacle.depth, obstacle.width, obstacle.clearanceAbove, obstacle.landingSpace, obstacle.landingHeight,
/// gap.present, gap.distance, gap.width, gap.drop. False for any other name.
[[nodiscard]] bool ShapeValue(const SurroundingShape& shape, std::string_view name, double& out) noexcept;

[[nodiscard]] std::span<const std::string_view> ShapeNames() noexcept;
[[nodiscard]] bool IsShapeName(std::string_view name) noexcept;

} // namespace AE::PoseDrive
