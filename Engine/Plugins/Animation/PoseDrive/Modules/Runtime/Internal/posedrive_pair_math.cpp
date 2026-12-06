// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_pair_math.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace AE::PoseDrive {

namespace {

constexpr float kPi = std::numbers::pi_v<float>;

/// A planar vector (x, z) turned by a yaw: local +Z becomes (sin, cos), local +X becomes (cos, -sin).
[[nodiscard]] Math::Vector3 Turn(const float yaw, const Math::Vector3& v) noexcept {
    const float s = std::sin(yaw);
    const float c = std::cos(yaw);
    return Math::Vector3{v.x * c + v.z * s, v.y, -v.x * s + v.z * c};
}

[[nodiscard]] Math::Vector3 Add(const Math::Vector3& a, const Math::Vector3& b) noexcept {
    return Math::Vector3{a.x + b.x, a.y + b.y, a.z + b.z};
}

} // namespace

float WrapAngle(const float radians) noexcept {
    if (!std::isfinite(radians)) {
        return 0.0F;
    }
    float wrapped = std::fmod(radians, 2.0F * kPi);
    if (wrapped > kPi) {
        wrapped -= 2.0F * kPi;
    } else if (wrapped <= -kPi) {
        wrapped += 2.0F * kPi;
    }
    return wrapped;
}

PlanarPose Compose(const PlanarPose& frame, const PlanarPose& local) noexcept {
    return PlanarPose{Add(frame.position, Turn(frame.yaw, local.position)), WrapAngle(frame.yaw + local.yaw)};
}

PlanarPose Inverse(const PlanarPose& pose) noexcept {
    const Math::Vector3 back = Turn(-pose.yaw, pose.position);
    return PlanarPose{Math::Vector3{-back.x, -back.y, -back.z}, WrapAngle(-pose.yaw)};
}

PlanarPose Relative(const PlanarPose& from, const PlanarPose& target) noexcept {
    return Compose(Inverse(from), target);
}

Math::Vector3 TransformPoint(const PlanarPose& frame, const Math::Vector3& local) noexcept {
    return Add(frame.position, Turn(frame.yaw, local));
}

PlanarPose PlaceByAnchor(const PlanarPose& worldAnchor, const PlanarPose& clipAnchor) noexcept {
    return Compose(worldAnchor, Inverse(clipAnchor));
}

PoseGap Gap(const PlanarPose& a, const PlanarPose& b) noexcept {
    const float dx = b.position.x - a.position.x;
    const float dz = b.position.z - a.position.z;
    return PoseGap{std::sqrt(dx * dx + dz * dz), std::fabs(b.position.y - a.position.y), std::fabs(WrapAngle(b.yaw - a.yaw))};
}

bool WithinGap(const PoseGap& gap, const float groundLimit, const float heightLimit, const float turnLimit) noexcept {
    return gap.ground <= groundLimit && gap.height <= heightLimit && gap.turn <= turnLimit;
}

ContactFit FitContacts(const std::span<const ContactPair> pairs) noexcept {
    ContactFit fit;
    double total = 0.0;
    double sx = 0.0;
    double sz = 0.0;
    double sy = 0.0;
    double tx = 0.0;
    double tz = 0.0;
    double ty = 0.0;
    for (const ContactPair& pair : pairs) {
        if (!Math::IsFinite(pair.source) || !Math::IsFinite(pair.target)) {
            return fit;
        }
        if (!std::isfinite(pair.weight) || pair.weight <= 0.0F) {
            continue;
        }
        const double w = pair.weight;
        total += w;
        sx += w * pair.source.x;
        sz += w * pair.source.z;
        sy += w * pair.source.y;
        tx += w * pair.target.x;
        tz += w * pair.target.z;
        ty += w * pair.target.y;
    }
    if (total <= 0.0) {
        return fit;
    }
    sx /= total;
    sz /= total;
    sy /= total;
    tx /= total;
    tz /= total;
    ty /= total;
    // The turn that best carries the centred sources onto the centred targets (a rotation in the (x, z) plane).
    double dot = 0.0;
    double cross = 0.0;
    for (const ContactPair& pair : pairs) {
        if (pair.weight <= 0.0F) {
            continue;
        }
        const double w = pair.weight;
        const double ax = pair.source.x - sx;
        const double az = pair.source.z - sz;
        const double bx = pair.target.x - tx;
        const double bz = pair.target.z - tz;
        dot += w * (ax * bx + az * bz);
        cross += w * (ax * bz - az * bx);
    }
    float yaw = 0.0F;
    if (std::hypot(dot, cross) > 1.0e-9) {
        // The standard rotation angle is atan2(cross, dot); this plugin's yaw turns the other way round.
        yaw = static_cast<float>(-std::atan2(cross, dot));
        fit.turnKnown = true;
    }
    const Math::Vector3 centre = Turn(yaw, Math::Vector3{static_cast<float>(sx), 0.0F, static_cast<float>(sz)});
    fit.pose.yaw = yaw;
    fit.pose.position = Math::Vector3{static_cast<float>(tx) - centre.x, static_cast<float>(ty - sy), static_cast<float>(tz) - centre.z};
    fit.ok = true;
    double squares = 0.0;
    for (const ContactPair& pair : pairs) {
        if (pair.weight <= 0.0F) {
            continue;
        }
        const Math::Vector3 moved = TransformPoint(fit.pose, pair.source);
        const double dx = moved.x - pair.target.x;
        const double dz = moved.z - pair.target.z;
        squares += static_cast<double>(pair.weight) * (dx * dx + dz * dz);
    }
    fit.residual = static_cast<float>(std::sqrt(squares / total));
    return fit;
}

float CorrectionWeight(const float progress, const float from, const float to) noexcept {
    if (!std::isfinite(progress) || !std::isfinite(from) || !std::isfinite(to)) {
        return 0.0F;
    }
    const float start = std::clamp(from, 0.0F, 1.0F);
    const float end = std::clamp(to, 0.0F, 1.0F);
    if (end <= start) {
        return progress >= end ? 1.0F : 0.0F;
    }
    const float t = std::clamp((progress - start) / (end - start), 0.0F, 1.0F);
    return t * t * (3.0F - 2.0F * t);
}

PlanarPose CorrectionBetween(const PlanarPose& from, const PlanarPose& to) noexcept {
    return PlanarPose{Math::Vector3{to.position.x - from.position.x, to.position.y - from.position.y, to.position.z - from.position.z},
                      WrapAngle(to.yaw - from.yaw)};
}

PlanarPose ApplyCorrection(const PlanarPose& pose, const PlanarPose& correction, const float weight) noexcept {
    const float w = std::isfinite(weight) ? std::clamp(weight, 0.0F, 1.0F) : 0.0F;
    return PlanarPose{Math::Vector3{pose.position.x + correction.position.x * w, pose.position.y + correction.position.y * w,
                                    pose.position.z + correction.position.z * w},
                      WrapAngle(pose.yaw + correction.yaw * w)};
}

} // namespace AE::PoseDrive
