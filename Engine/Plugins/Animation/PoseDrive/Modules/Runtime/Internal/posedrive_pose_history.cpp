// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_pose_history.h"

#include <algorithm>
#include <cmath>

namespace AE::PoseDrive {

namespace {
constexpr float kPi = 3.14159265358979F;
/// Half the span the velocity at a past instant is measured over.
constexpr float kVelocityHalfSpan = 0.05F;

float ShortestAngle(float from, float to) noexcept {
    float delta = std::fmod(to - from, 2.0F * kPi);
    if (delta > kPi) {
        delta -= 2.0F * kPi;
    } else if (delta < -kPi) {
        delta += 2.0F * kPi;
    }
    return delta;
}
} // namespace

PoseHistory::PoseHistory(const float windowSeconds) noexcept
    : m_window(std::isfinite(windowSeconds) && windowSeconds > 0.0F ? std::min(windowSeconds, kMaximumHistorySeconds) : kDefaultHistorySeconds) {}

void PoseHistory::Clear() noexcept {
    m_samples.clear();
}

float PoseHistory::Reach() const noexcept {
    return m_samples.size() < 2U ? 0.0F : m_samples.back().time - m_samples.front().time;
}

void PoseHistory::Record(const float timeSeconds, const PlanarVector& worldPosition, const float headingRadians) {
    if (!std::isfinite(timeSeconds) || !std::isfinite(worldPosition.x) || !std::isfinite(worldPosition.z) || !std::isfinite(headingRadians)) {
        Clear();
        return;
    }
    if (!m_samples.empty() && timeSeconds <= m_samples.back().time) {
        Clear();
    }
    m_samples.push_back({timeSeconds, worldPosition, headingRadians});
    // Keep one sample older than the window so the oldest instant of the window can still be interpolated.
    while (m_samples.size() > 2U && m_samples[1].time <= timeSeconds - m_window) {
        m_samples.pop_front();
    }
    while (m_samples.size() > kMaximumHistorySamples) {
        m_samples.pop_front();
    }
}

bool PoseHistory::WorldAt(const float time, PlanarVector& position, float& heading) const noexcept {
    if (m_samples.empty() || time < m_samples.front().time || time > m_samples.back().time) {
        return false;
    }
    const auto upper = std::lower_bound(m_samples.begin(), m_samples.end(), time, [](const Entry& entry, const float value) { return entry.time < value; });
    if (upper == m_samples.begin()) {
        position = upper->position;
        heading = upper->heading;
        return true;
    }
    const Entry& after = *upper;
    const Entry& before = *(upper - 1);
    const float span = after.time - before.time;
    const float t = span > 0.0F ? (time - before.time) / span : 1.0F;
    position = PlanarVector{before.position.x + (after.position.x - before.position.x) * t,
                            before.position.z + (after.position.z - before.position.z) * t};
    heading = before.heading + ShortestAngle(before.heading, after.heading) * t;
    return true;
}

bool PoseHistory::Sample(const float secondsAgo, HistoryPoint& out) const noexcept {
    if (m_samples.empty() || !std::isfinite(secondsAgo) || secondsAgo < 0.0F) {
        return false;
    }
    const Entry& newest = m_samples.back();
    const float time = newest.time - secondsAgo;
    PlanarVector world;
    float heading = 0.0F;
    if (!WorldAt(time, world, heading)) {
        return false;
    }
    const PlanarVector offset{world.x - newest.position.x, world.z - newest.position.z};
    const PlanarVector facing{std::sin(heading), std::cos(heading)};

    // The velocity then: the move over a short span around that instant (one-sided at the ends), in the frame it had.
    const float low = std::max(time - kVelocityHalfSpan, m_samples.front().time);
    const float high = std::min(time + kVelocityHalfSpan, newest.time);
    PlanarVector velocity;
    PlanarVector a;
    PlanarVector b;
    float headingA = 0.0F;
    float headingB = 0.0F;
    if (high > low && WorldAt(low, a, headingA) && WorldAt(high, b, headingB)) {
        const float inverse = 1.0F / (high - low);
        velocity = ToCharacterFrame(PlanarVector{(b.x - a.x) * inverse, (b.z - a.z) * inverse}, heading);
    }
    out.position = ToCharacterFrame(offset, newest.heading);
    out.facing = ToCharacterFrame(facing, newest.heading);
    out.velocity = velocity;
    return true;
}

} // namespace AE::PoseDrive
