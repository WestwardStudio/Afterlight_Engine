// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_obstacle_shape.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace AE::PoseDrive {

namespace {

constexpr float kEpsilon = 1.0e-4F;
/// How far behind the face the first column of the top is taken.
constexpr float kInsideFace = 0.02F;
constexpr std::size_t kMaximumFaceHeights = 16U;

struct Frame final {
    Math::Vector3 origin;
    Math::Vector3 forward;
    Math::Vector3 right;

    [[nodiscard]] Math::Vector3 At(const float ahead, const float side, const float up) const noexcept {
        return Math::Vector3{origin.x + forward.x * ahead + right.x * side, origin.y + up,
                             origin.z + forward.z * ahead + right.z * side};
    }
};

[[nodiscard]] Frame MakeFrame(const Math::Vector3& position, const float headingRadians) noexcept {
    const float forwardX = std::sin(headingRadians);
    const float forwardZ = std::cos(headingRadians);
    return Frame{position, Math::Vector3{forwardX, 0.0F, forwardZ}, Math::Vector3{forwardZ, 0.0F, -forwardX}};
}

[[nodiscard]] bool UsableInput(const Math::Vector3& position, const float heading, const ProbeRayFn& cast) noexcept {
    return static_cast<bool>(cast) && Math::IsFinite(position) && std::isfinite(heading);
}

[[nodiscard]] bool Steep(const ProbeHit& hit) noexcept {
    return std::fabs(hit.normal.y) < 0.5F;
}

/// The surface straight below a point `above` metres over the feet: its height over the feet, or false when there is
/// none within `range`. A ray that starts inside something reports a distance of 0.
struct Column final {
    bool hit = false;
    bool inside = false;
    float height = 0.0F;
    float normalY = 1.0F;
};

[[nodiscard]] Column ColumnAt(const Frame& frame, const float ahead, const float side, const float above, const float range,
                              const ProbeRayFn& cast) {
    Column column;
    ProbeHit hit;
    if (cast(frame.At(ahead, side, above), Math::Vector3{0.0F, -1.0F, 0.0F}, range, hit)) {
        column.hit = true;
        column.inside = hit.distance <= kEpsilon;
        column.height = above - hit.distance;
        column.normalY = hit.normal.y;
    }
    return column;
}

/// The first surface below a point `start` metres over the feet at a column. A start that lies inside something is moved
/// up until it is out, so a beam or a ceiling higher up is never mistaken for the top. `inside` stays set when it is
/// still inside at `limit`.
[[nodiscard]] Column TopColumn(const Frame& frame, const float ahead, const float start, const float limit, const ShapeSettings& settings,
                               const ProbeRayFn& cast) {
    float height = start;
    for (;;) {
        Column column = ColumnAt(frame, ahead, 0.0F, height, height + settings.gapDepthRange, cast);
        if (!column.inside) {
            return column;
        }
        height += settings.step;
        if (height > limit) {
            return column;
        }
    }
}

} // namespace

std::string ValidateShapeSettings(const ShapeSettings& s) {
    const auto positive = [](const float value, const float high) { return std::isfinite(value) && value > 0.0F && value <= high; };
    if (s.faceHeights.empty() || s.faceHeights.size() > kMaximumFaceHeights) {
        return "faceHeights needs 1 to 16 heights";
    }
    for (const float height : s.faceHeights) {
        if (!std::isfinite(height) || height < 0.0F || height > 10.0F) {
            return "a face height must be between 0 and 10 metres";
        }
    }
    if (!positive(s.faceRange, 20.0F)) {
        return "faceRange must be above 0 and at most 20 metres";
    }
    if (!positive(s.maxHeight, 20.0F)) {
        return "maxHeight must be above 0 and at most 20 metres";
    }
    if (!positive(s.maxDepth, 50.0F) || !positive(s.maxWidth, 50.0F) || !positive(s.landingRange, 50.0F) ||
        !positive(s.clearanceRange, 50.0F) || !positive(s.gapRange, 100.0F) || !positive(s.gapDepthRange, 100.0F)) {
        return "a range must be above 0 and at most 50 metres (100 for a gap)";
    }
    if (!std::isfinite(s.step) || s.step < 0.02F || s.step > 1.0F) {
        return "step must be between 0.02 and 1 metre";
    }
    if (!positive(s.topTolerance, 2.0F) || !positive(s.levelTolerance, 2.0F) || !positive(s.gapMinimumDrop, 10.0F)) {
        return "a tolerance must be above 0";
    }
    if (!std::isfinite(s.stepUp) || s.stepUp < 0.0F || s.stepUp > 5.0F) {
        return "stepUp must be between 0 and 5 metres";
    }
    // The scans take at most about this many rays; a tiny step over long ranges would stall a frame.
    const float rays = (s.maxDepth + s.landingRange + s.gapRange + s.maxWidth * 2.0F) / s.step;
    if (rays > 4000.0F) {
        return "the step is too small for the ranges: it would need more than 4000 rays";
    }
    return {};
}

ObstacleShape MeasureObstacle(const Math::Vector3& position, const float headingRadians, const ShapeSettings& settings,
                              const ProbeRayFn& cast) {
    ObstacleShape shape;
    shape.distance = settings.faceRange;
    shape.clearanceAbove = settings.clearanceRange;
    if (!UsableInput(position, headingRadians, cast) || !ValidateShapeSettings(settings).empty()) {
        return shape;
    }
    const Frame frame = MakeFrame(position, headingRadians);

    // The face: the nearest steep surface among the rays, remembering which ray found it to follow it sideways.
    float faceHeight = 0.0F;
    bool found = false;
    ProbeHit face;
    for (const float height : settings.faceHeights) {
        if (height >= settings.maxHeight) {
            continue;
        }
        ProbeHit hit;
        if (cast(frame.At(0.0F, 0.0F, height), frame.forward, settings.faceRange, hit) && Steep(hit) && (!found || hit.distance < face.distance)) {
            found = true;
            face = hit;
            faceHeight = height;
        }
    }
    if (!found) {
        return shape;
    }
    shape.present = true;
    shape.distance = face.distance;

    // The top: columns dropped from above, first just inside the face, then behind it while the top stays the same.
    const Column first = TopColumn(frame, face.distance + kInsideFace, faceHeight, settings.maxHeight, settings, cast);
    if (first.inside) {
        shape.height = settings.maxHeight;
        shape.tallerThanScan = true;
    } else if (first.hit) {
        shape.height = first.height;
    } else {
        shape.height = faceHeight;   // nothing under the first column: the face is all there is
    }

    if (!shape.tallerThanScan) {
        const int columns = static_cast<int>(std::floor(settings.maxDepth / settings.step));
        const float scanStart = shape.height + settings.topTolerance;
        int plateau = 0;
        Column end;
        bool ended = false;
        for (int k = 0; k < columns; ++k) {
            const Column column = TopColumn(frame, face.distance + kInsideFace + static_cast<float>(k) * settings.step, scanStart,
                                            settings.maxHeight, settings, cast);
            if (column.hit && !column.inside && std::fabs(column.height - shape.height) <= settings.topTolerance) {
                ++plateau;
                continue;
            }
            end = column;
            ended = true;
            break;
        }
        shape.depth = static_cast<float>(plateau) * settings.step;
        shape.depthUnbounded = !ended;

        // The room above the top.
        ProbeHit ceiling;
        const Math::Vector3 topPoint = frame.At(face.distance + kInsideFace + 0.5F * std::min(shape.depth, settings.step), 0.0F, shape.height + 0.05F);
        if (cast(topPoint, Math::Vector3{0.0F, 1.0F, 0.0F}, settings.clearanceRange, ceiling)) {
            shape.clearanceAbove = ceiling.distance + 0.05F;
        }

        // What lies behind: ground lower than the top, then how far it stays level.
        if (ended && end.hit && !end.inside && end.height < shape.height - settings.topTolerance && end.normalY > 0.7F) {
            shape.hasLanding = true;
            shape.landingHeight = end.height;
            const int landingColumns = static_cast<int>(std::floor(settings.landingRange / settings.step));
            int level = 0;
            for (int k = 0; k < landingColumns; ++k) {
                const float ahead = face.distance + kInsideFace + static_cast<float>(plateau + k) * settings.step;
                const Column column = TopColumn(frame, ahead, scanStart, settings.maxHeight, settings, cast);
                if (!column.hit || column.inside || column.normalY <= 0.7F || std::fabs(column.height - end.height) > settings.levelTolerance) {
                    break;
                }
                ++level;
            }
            shape.landingSpace = static_cast<float>(level) * settings.step;
        }
    }

    // The width: the face followed to each side at the ray that found it, while a steep surface stays near the same distance.
    const int sideColumns = static_cast<int>(std::floor((settings.maxWidth * 0.5F) / settings.step));
    const auto follow = [&](const float direction, bool& beyond) {
        int last = 0;
        beyond = true;
        for (int k = 1; k <= sideColumns; ++k) {
            ProbeHit hit;
            const bool same = cast(frame.At(0.0F, direction * static_cast<float>(k) * settings.step, faceHeight), frame.forward,
                                   face.distance + settings.topTolerance, hit) &&
                              Steep(hit) && std::fabs(hit.distance - face.distance) <= settings.topTolerance;
            if (!same) {
                beyond = false;
                break;
            }
            last = k;
        }
        return static_cast<float>(last) * settings.step;
    };
    bool leftBeyond = false;
    bool rightBeyond = false;
    shape.leftExtent = follow(-1.0F, leftBeyond);
    shape.rightExtent = follow(1.0F, rightBeyond);
    shape.width = shape.leftExtent + shape.rightExtent;
    shape.widthBeyondScan = leftBeyond || rightBeyond;
    return shape;
}

GapShape MeasureGap(const Math::Vector3& position, const float headingRadians, const ShapeSettings& settings, const ProbeRayFn& cast) {
    GapShape gap;
    gap.distance = settings.gapRange;
    if (!UsableInput(position, headingRadians, cast) || !ValidateShapeSettings(settings).empty()) {
        return gap;
    }
    const Frame frame = MakeFrame(position, headingRadians);
    const float range = settings.stepUp + settings.gapDepthRange;
    const Column under = ColumnAt(frame, 0.0F, 0.0F, settings.stepUp, range, cast);
    if (!under.hit || under.inside) {
        return gap;   // nothing to measure from
    }
    const float baseline = under.height;
    const int columns = static_cast<int>(std::floor(settings.gapRange / settings.step));
    const auto missing = [&](const Column& column) {
        return !column.hit || (!column.inside && column.height < baseline - settings.gapMinimumDrop);
    };
    int start = -1;
    int end = -1;
    float deepest = 0.0F;
    bool noFloor = false;
    for (int k = 1; k <= columns; ++k) {
        const Column column = ColumnAt(frame, static_cast<float>(k) * settings.step, 0.0F, settings.stepUp, range, cast);
        if (start < 0) {
            if (missing(column)) {
                start = k;
                deepest = column.hit ? baseline - column.height : settings.gapDepthRange;
                noFloor = !column.hit;
            }
            continue;
        }
        if (!missing(column)) {
            end = k;
            gap.farHeight = column.inside ? settings.stepUp : column.height;
            gap.hasFarSide = true;
            break;
        }
        deepest = std::max(deepest, column.hit ? baseline - column.height : settings.gapDepthRange);
        noFloor = noFloor || !column.hit;
    }
    if (start < 0) {
        return gap;
    }
    gap.present = true;
    gap.distance = static_cast<float>(start) * settings.step;
    gap.width = (gap.hasFarSide ? static_cast<float>(end - start) : static_cast<float>(columns - start + 1)) * settings.step;
    gap.drop = std::min(deepest, settings.gapDepthRange);
    gap.bottomless = noFloor;
    return gap;
}

SurroundingShape MeasureShape(const Math::Vector3& position, const float headingRadians, const ShapeSettings& settings,
                              const ProbeRayFn& cast) {
    return SurroundingShape{MeasureObstacle(position, headingRadians, settings, cast), MeasureGap(position, headingRadians, settings, cast)};
}

bool ShapeValue(const SurroundingShape& shape, const std::string_view name, double& out) noexcept {
    if (name == "obstacle.present") {
        out = shape.obstacle.present ? 1.0 : 0.0;
    } else if (name == "obstacle.distance") {
        out = shape.obstacle.distance;
    } else if (name == "obstacle.height") {
        out = shape.obstacle.height;
    } else if (name == "obstacle.depth") {
        out = shape.obstacle.depth;
    } else if (name == "obstacle.width") {
        out = shape.obstacle.width;
    } else if (name == "obstacle.clearanceAbove") {
        out = shape.obstacle.clearanceAbove;
    } else if (name == "obstacle.landingSpace") {
        out = shape.obstacle.landingSpace;
    } else if (name == "obstacle.landingHeight") {
        out = shape.obstacle.landingHeight;
    } else if (name == "gap.present") {
        out = shape.gap.present ? 1.0 : 0.0;
    } else if (name == "gap.distance") {
        out = shape.gap.distance;
    } else if (name == "gap.width") {
        out = shape.gap.width;
    } else if (name == "gap.drop") {
        out = shape.gap.drop;
    } else {
        return false;
    }
    return true;
}

std::span<const std::string_view> ShapeNames() noexcept {
    static constexpr std::array<std::string_view, 12> kNames{
        "obstacle.present", "obstacle.distance", "obstacle.height",      "obstacle.depth",
        "obstacle.width",   "obstacle.clearanceAbove", "obstacle.landingSpace", "obstacle.landingHeight",
        "gap.present",      "gap.distance",      "gap.width",            "gap.drop"};
    return kNames;
}

bool IsShapeName(const std::string_view name) noexcept {
    double ignored = 0.0;
    return ShapeValue(SurroundingShape{}, name, ignored);
}

} // namespace AE::PoseDrive
