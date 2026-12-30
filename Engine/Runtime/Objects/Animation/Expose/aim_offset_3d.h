// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include <cmath>
#include "entity.h"
#include "vector3.h"

namespace AE::Scene {

/// Authored angles are degrees. Influences are cumulative percentages of the corresponding view angle.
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

    // Opt in for existing pitch-only scenes. Forward yaw is measured from local -Z.
    bool yawEnabled = false;
    float forwardYaw = 0.0F;
    float yawLeft = 85.0F;
    float yawRight = 85.0F;
    float yawSmoothSeconds = 0.055F;
    float spineYaw = 55.0F;
    float shoulderYaw = 95.0F;
    float neckYaw = 80.0F;
    float headYaw = 100.0F;
    float weaponYaw = 100.0F;
    bool turnInPlace = true;
    float turnThreshold = 55.0F;
    float turnResidual = 8.0F;
    float turnSpeed = 165.0F;
    float stepAngle = 55.0F;
    float stepBend = 28.0F;
    float stationarySpeed = 0.12F;

    // Presentation history in world radians. Never serialize or feed it back into locomotion.
    struct TurnState {
        Math::Vector3 position{};
        float heading = 0.F;
        float aim = 0.F;
        float step = 0.F;
        float progress = 0.F;
        bool active = false;
        bool initialized = false;
    } turn;

    // Filter history belongs to this binding only and never enters a scene file.
    Entity previousCamera = kInvalidEntity;
    Entity previousSkeleton = kInvalidEntity;
    float filteredPitch = 0.F;
};

[[nodiscard]] inline bool IsAimOffset3DValid(const AimOffset3DComponent& a) noexcept {
    const auto bounded = [](float v, float limit) { return v >= 0.F && v <= limit; };
    return bounded(a.pitchUp, 90.F) && bounded(a.pitchDown, 90.F) && bounded(a.smoothSeconds, 2.F) &&
           a.forwardYaw >= -180.F && a.forwardYaw <= 180.F &&
           a.yawLeft >= 0.F && a.yawLeft <= 180.F &&
           a.yawRight >= 0.F && a.yawRight <= 180.F &&
           a.yawSmoothSeconds >= 0.F && a.yawSmoothSeconds <= 2.F &&
           a.spineYaw >= 0.F && a.spineYaw <= 100.F &&
           a.shoulderYaw >= 0.F && a.shoulderYaw <= 100.F &&
           a.neckYaw >= 0.F && a.neckYaw <= 100.F &&
           a.headYaw >= 0.F && a.headYaw <= 100.F &&
           a.weaponYaw >= 0.F && a.weaponYaw <= 100.F &&
           a.turnThreshold >= 1.F && a.turnThreshold <= 180.F &&
           a.turnResidual >= 0.F && a.turnResidual <= 179.F &&
           a.turnSpeed >= 1.F && a.turnSpeed <= 1080.F &&
           a.stepAngle >= 1.F && a.stepAngle <= 120.F &&
           a.stepBend >= 0.F && a.stepBend <= 90.F &&
           a.stationarySpeed >= 0.F && a.stationarySpeed <= 5.F &&
           a.turnResidual < a.turnThreshold &&
           bounded(a.spineInfluence, 100.F) && bounded(a.shoulderInfluence, 100.F) &&
           bounded(a.neckInfluence, 100.F) && bounded(a.headInfluence, 100.F) &&
           bounded(a.weaponInfluence, 100.F) && bounded(a.gripInfluence, 100.F) && Math::IsFinite(a.gripOffset);
}

} // namespace AE::Scene
