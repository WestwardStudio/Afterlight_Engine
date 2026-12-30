// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include <cmath>
#include "entity.h"
#include "vector3.h"

namespace AE::Scene {

/// Authored angles are degrees. Influences are cumulative percentages of the view pitch.
struct AimOffset3DComponent final {
    Entity skeleton = kInvalidEntity;
    Entity camera = kInvalidEntity;
    bool enabled = true;
    float pitchUp = 85.F;
    float pitchDown = 88.F;
    float smoothSeconds = .08F;
    float spineInfluence = 16.F;
    float shoulderInfluence = 78.F;
    float neckInfluence = 55.F;
    float headInfluence = 75.F;
    bool weaponAlignment = true;
    float weaponInfluence = 100.F;
    bool leftHandIK = true;
    float gripInfluence = 100.F;
    Math::Vector3 gripOffset{};

    // Filter history belongs to this binding only and never enters a scene file.
    Entity previousCamera = kInvalidEntity;
    Entity previousSkeleton = kInvalidEntity;
    float filteredPitch = 0.F;
};

[[nodiscard]] inline bool IsAimOffset3DValid(const AimOffset3DComponent& a) noexcept {
    const auto bounded = [](float v, float limit) { return v >= 0.F && v <= limit; };
    return bounded(a.pitchUp, 90.F) && bounded(a.pitchDown, 90.F) && bounded(a.smoothSeconds, 2.F) &&
           bounded(a.spineInfluence, 100.F) && bounded(a.shoulderInfluence, 100.F) &&
           bounded(a.neckInfluence, 100.F) && bounded(a.headInfluence, 100.F) &&
           bounded(a.weaponInfluence, 100.F) && bounded(a.gripInfluence, 100.F) && Math::IsFinite(a.gripOffset);
}

} // namespace AE::Scene
