// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include <cmath>
#include <string>
#include "asset_guid.h"
#include "entity.h"
#include "vector3.h"

namespace AE::Scene {

struct AnimationSocket3DComponent final {
    Entity skeleton = kInvalidEntity;
    Entity prop = kInvalidEntity;
    bool enabled = true;
    std::string hostBone = "tag_hand_r";
    std::string propBone = "";
    std::string remap = "";
    bool autoMatch = true;
    bool strict = false;
    Asset::AssetGuid clip = {};
    bool autoplay = true;
    bool loop = true;
    bool detachAtEnd = false;
    float startSeconds = 0.F;
    float speed = 1.F;
    float weight = 1.F;
    float blendIn = 0.F;
    float blendOut = 0.F;
    bool inheritPosition = true;
    bool inheritRotation = true;
    bool inheritScale = true;
    Math::Vector3 offset = {};
    Math::Vector3 degrees = {};
    Math::Vector3 scale = {1.F,1.F,1.F};

    // Transient playback state. Rebinding either skeleton restarts the shared clock.
    Entity activeHost = kInvalidEntity;
    Entity activeProp = kInvalidEntity;
    Asset::AssetGuid activeClip{};
    double elapsed = 0;
    bool bound = false;
    unsigned missingTracks = 0;
};

inline bool IsAnimationSocket3DValid(const AnimationSocket3DComponent& a) noexcept {
    const auto positive = [](float f) { return std::isfinite(f) && f >= 0.F; };
    return positive(a.speed) && positive(a.startSeconds) && positive(a.weight) && a.weight <= 1.F &&
           positive(a.blendIn) && positive(a.blendOut) && Math::IsFinite(a.offset) &&
           Math::IsFinite(a.degrees) && Math::IsFinite(a.scale);
}

} // namespace AE::Scene
