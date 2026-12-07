// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_environment_profile.h"

#include <vector>

namespace AE::PoseDrive {

// Tries an environment profile without a running game: the boxes of its test scene answer the probes' rays, and the
// same `ProbeEnvironment` and `MeasureShape` that the node runs measure them. What this shows is what the node would
// measure in a world made of those boxes; the engine's own colliders (spheres, meshes, characters) are not here.

/// A ray function over the boxes (each a solid, turned about +Y). The nearest face the ray enters wins; a ray that starts
/// inside a box hits it at distance 0, as the engine's ray cast does (the shape probes rely on it).
[[nodiscard]] ProbeRayFn SceneRayCaster(std::vector<SceneBox> scene);

struct SceneMeasurement final {
    EnvironmentSample environment;
    SurroundingShape shape;
};

/// What a character standing at `position` (its feet) and facing `headingRadians` (yaw: 0 along +Z, positive toward +X)
/// measures in the profile's scene with the profile's probe and shape settings.
[[nodiscard]] SceneMeasurement MeasureScene(const EnvironmentProfile& profile, const Math::Vector3& position, float headingRadians);

} // namespace AE::PoseDrive
