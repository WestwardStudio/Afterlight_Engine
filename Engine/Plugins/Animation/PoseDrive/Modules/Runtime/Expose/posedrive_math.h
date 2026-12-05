// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

// The little vector math PoseDrive needs, its own so the plugin depends on no engine header. Right handed, Hamilton
// quaternions (x, y, z, w), the layout the plugin SDK's animation service uses.

#include <cmath>

namespace AE::PoseDrive::Math {

struct Vector3 final {
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
    [[nodiscard]] constexpr bool operator==(const Vector3&) const noexcept = default;
};

struct Quaternion final {
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
    float w = 1.0F;
    [[nodiscard]] constexpr bool operator==(const Quaternion&) const noexcept = default;
};

[[nodiscard]] inline bool IsFinite(const Vector3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

/// `Multiply(a, b)` rotates by `b` first, then `a`.
[[nodiscard]] inline Quaternion Multiply(const Quaternion& a, const Quaternion& b) noexcept {
    return Quaternion{
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    };
}

[[nodiscard]] inline Vector3 RotateVector(const Quaternion& q, const Vector3& v) noexcept {
    const Vector3 axis{q.x, q.y, q.z};
    const auto cross = [](const Vector3& a, const Vector3& b) {
        return Vector3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    };
    const Vector3 c = cross(axis, v);
    const Vector3 twice{c.x * 2.0F, c.y * 2.0F, c.z * 2.0F};
    const Vector3 correction = cross(axis, twice);
    return Vector3{v.x + twice.x * q.w + correction.x, v.y + twice.y * q.w + correction.y,
                   v.z + twice.z * q.w + correction.z};
}

} // namespace AE::PoseDrive::Math
