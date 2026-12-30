// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include <array>
#include <cmath>
#include "asset_guid.h"
#include "entity.h"
#include "vector3.h"
#include "quaternion.h"

namespace AE::Scene {

enum class TurnMode { Procedural, Animation, Hybrid };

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

    TurnMode turnMode = TurnMode::Hybrid;
    Asset::AssetGuid turnLeft45{};
    Asset::AssetGuid turnLeft90{};
    Asset::AssetGuid turnLeft180{};
    Asset::AssetGuid turnRight45{};
    Asset::AssetGuid turnRight90{};
    Asset::AssetGuid turnRight180{};
    [[nodiscard]] std::array<Asset::AssetGuid, 6> TurnClips() const noexcept {
        return {turnLeft45, turnLeft90, turnLeft180, turnRight45, turnRight90, turnRight180};
    }
    bool turnFallback = true;
    bool warpTurn = true;
    bool plantFeet = true;
    float turnRate = 1.0F;
    float turnBlendIn = 0.09F;
    float turnBlendOut = 0.11F;
    float minStepSeconds = 0.44F;
    float turnDeadband = 3.0F;
    float motionGrace = 0.08F;

    // Presentation history in world radians. Never serialize or feed it back into locomotion.
    struct TurnState {
        Math::Vector3 position{};
        float heading = 0.F;
        float aim = 0.F;
        float step = 0.F;
        float progress = 0.F;
        bool active = false;
        bool initialized = false;
        Asset::AssetGuid clip{};
        float duration = 0.F;
        float movingSeconds = 0.F;
        struct Contact {
            Math::Vector3 position{};
            Math::Quaternion rotation{};
            bool locked = false;
        };
        std::array<Contact, 2> contacts{};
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
           a.turnMode >= TurnMode::Procedural && a.turnMode <= TurnMode::Hybrid &&
           a.turnRate >= 0.1F && a.turnRate <= 4.0F &&
           a.turnBlendIn >= 0.0F && a.turnBlendIn <= 2.0F &&
           a.turnBlendOut >= 0.0F && a.turnBlendOut <= 2.0F &&
           a.minStepSeconds >= 0.1F && a.minStepSeconds <= 2.0F &&
           a.turnDeadband >= 0.0F && a.turnDeadband <= 30.0F &&
           a.motionGrace >= 0.0F && a.motionGrace <= 1.0F &&
           a.turnResidual < a.turnThreshold &&
           bounded(a.spineInfluence, 100.F) && bounded(a.shoulderInfluence, 100.F) &&
           bounded(a.neckInfluence, 100.F) && bounded(a.headInfluence, 100.F) &&
           bounded(a.weaponInfluence, 100.F) && bounded(a.gripInfluence, 100.F) && Math::IsFinite(a.gripOffset);
}

} // namespace AE::Scene
