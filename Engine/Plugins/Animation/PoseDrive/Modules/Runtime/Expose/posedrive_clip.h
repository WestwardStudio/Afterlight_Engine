// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_math.h"

#include <cstdint>
#include <string>
#include <vector>

namespace AE::PoseDrive {

/// A bone's transform relative to its parent.
struct LocalTransform final {
    Math::Vector3 position;
    Math::Quaternion rotation;
    Math::Vector3 scale{1.0F, 1.0F, 1.0F};
};

struct ClipBone final {
    std::string name;
    /// Index of the parent in the same list, or -1.
    std::int32_t parent = -1;
    LocalTransform rest;
};

/// A named instant in a clip (the engine's animation events: an id and a time).
struct ClipMarker final {
    std::string id;
    double timeSeconds = 0.0;
};

struct CurveKey final {
    double timeSeconds = 0.0;
    float value = 0.0F;
};

/// A named value that changes over a clip, as keys in increasing time order.
struct ClipCurve final {
    std::string name;
    std::vector<CurveKey> keys;
};

/// What PoseDrive needs of an animation clip. The plugin implements it over the engine's animation service
/// (`ae.animation.v1`); a test implements it over plain data.
class PoseClip {
public:
    virtual ~PoseClip() = default;
    [[nodiscard]] virtual const std::string& Id() const noexcept = 0;
    [[nodiscard]] virtual double Duration() const noexcept = 0;
    /// True when the clip animates a skeleton.
    [[nodiscard]] virtual bool Skeletal() const noexcept = 0;
    /// True when the clip was conformed to the Humanoid.
    [[nodiscard]] virtual bool Conformed() const noexcept = 0;
    /// The rest skeleton, parents before children.
    [[nodiscard]] virtual const std::vector<ClipBone>& Bones() const noexcept = 0;
    /// Every bone's local transform at `timeSeconds` (clamped to the clip, or wrapped when `looping`); a bone the clip
    /// does not animate keeps its rest transform. `out` is resized to the bone count. False when it cannot be sampled.
    [[nodiscard]] virtual bool SampleLocal(double timeSeconds, bool looping, std::vector<LocalTransform>& out) const = 0;
    /// The clip's markers, in any order; none by default.
    [[nodiscard]] virtual const std::vector<ClipMarker>& Markers() const noexcept {
        static const std::vector<ClipMarker> none;
        return none;
    }
    /// The clip's curves; none by default (the engine's clips carry none yet).
    [[nodiscard]] virtual const std::vector<ClipCurve>& Curves() const noexcept {
        static const std::vector<ClipCurve> none;
        return none;
    }
};

} // namespace AE::PoseDrive
