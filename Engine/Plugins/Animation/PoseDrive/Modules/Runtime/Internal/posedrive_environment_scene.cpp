// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_environment_scene.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace AE::PoseDrive {

namespace {

using Math::Vector3;

/// A box with its turn worked out once.
struct Solid final {
    Vector3 center;
    Vector3 half;
    float cosYaw = 1.0F;
    float sinYaw = 0.0F;
};

/// World to the box's frame (turned by the yaw about +Y: local x' = x cos + z sin, z' = -x sin + z cos, so the inverse).
[[nodiscard]] Vector3 ToLocal(const Solid& s, const Vector3& v) noexcept {
    return Vector3{v.x * s.cosYaw - v.z * s.sinYaw, v.y, v.x * s.sinYaw + v.z * s.cosYaw};
}

[[nodiscard]] Vector3 ToWorld(const Solid& s, const Vector3& v) noexcept {
    return Vector3{v.x * s.cosYaw + v.z * s.sinYaw, v.y, -v.x * s.sinYaw + v.z * s.cosYaw};
}

[[nodiscard]] float Axis(const Vector3& v, const int axis) noexcept {
    return axis == 0 ? v.x : (axis == 1 ? v.y : v.z);
}

/// The nearest entry of the ray into the solid within `maxDistance`; the face's world normal. A start inside the solid
/// reports a distance of 0 (as the engine's ray cast does) and a normal against the ray. False for none.
[[nodiscard]] bool Enter(const Solid& solid, const Vector3& origin, const Vector3& direction, const float maxDistance, float& distance,
                         Vector3& normal) noexcept {
    const Vector3 o = ToLocal(solid, Vector3{origin.x - solid.center.x, origin.y - solid.center.y, origin.z - solid.center.z});
    const Vector3 d = ToLocal(solid, direction);
    float near = -std::numeric_limits<float>::max();
    float far = std::numeric_limits<float>::max();
    int nearAxis = -1;
    float nearSign = 0.0F;
    if (std::fabs(o.x) < solid.half.x && std::fabs(o.y) < solid.half.y && std::fabs(o.z) < solid.half.z) {
        distance = 0.0F;
        normal = Vector3{-direction.x, -direction.y, -direction.z};
        return true;
    }
    for (int axis = 0; axis < 3; ++axis) {
        const float start = Axis(o, axis);
        const float step = Axis(d, axis);
        const float half = Axis(solid.half, axis);
        if (std::fabs(step) < 1.0e-9F) {
            if (std::fabs(start) > half) {
                return false;
            }
            continue;
        }
        float t0 = (-half - start) / step;
        float t1 = (half - start) / step;
        float sign = -1.0F;
        if (t0 > t1) {
            std::swap(t0, t1);
            sign = 1.0F;
        }
        if (t0 > near) {
            near = t0;
            nearAxis = axis;
            nearSign = sign;
        }
        far = std::min(far, t1);
        if (near > far) {
            return false;
        }
    }
    if (nearAxis < 0 || near < 0.0F || near > maxDistance) {
        return false;
    }
    distance = near;
    Vector3 local{};
    (nearAxis == 0 ? local.x : (nearAxis == 1 ? local.y : local.z)) = nearSign;
    normal = ToWorld(solid, local);
    return true;
}

} // namespace

ProbeRayFn SceneRayCaster(std::vector<SceneBox> scene) {
    std::vector<Solid> solids;
    solids.reserve(scene.size());
    for (const SceneBox& box : scene) {
        solids.push_back(Solid{box.center, Vector3{box.size.x * 0.5F, box.size.y * 0.5F, box.size.z * 0.5F}, std::cos(box.yaw),
                               std::sin(box.yaw)});
    }
    return [solids = std::move(solids)](const Vector3& origin, const Vector3& direction, const float maxDistance, ProbeHit& hit) {
        bool found = false;
        float best = maxDistance;
        for (const Solid& solid : solids) {
            float distance = 0.0F;
            Vector3 normal;
            if (Enter(solid, origin, direction, best, distance, normal) && (!found || distance < best)) {
                found = true;
                best = distance;
                hit.distance = distance;
                hit.point = Vector3{origin.x + direction.x * distance, origin.y + direction.y * distance, origin.z + direction.z * distance};
                hit.normal = normal;
            }
        }
        return found;
    };
}

SceneMeasurement MeasureScene(const EnvironmentProfile& profile, const Math::Vector3& position, const float headingRadians) {
    const ProbeRayFn cast = SceneRayCaster(profile.scene);
    SceneMeasurement measurement;
    measurement.environment = ProbeEnvironment(position, headingRadians, profile.probe, cast);
    measurement.shape = MeasureShape(position, headingRadians, profile.shape, cast);
    return measurement;
}

} // namespace AE::PoseDrive
