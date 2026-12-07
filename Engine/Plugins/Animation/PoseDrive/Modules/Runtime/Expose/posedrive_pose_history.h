// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_trajectory.h"

#include <cstddef>
#include <deque>

namespace AE::PoseDrive {

// Where the character has really been. The straight-line guess of a trajectory channel's past offsets is only a guess;
// a character that is turning, or that has just stopped, was not on that line. The node records the root's world
// position and heading each frame and reads the past offsets of its trajectory and root-velocity channels from here.
// World space is planar (x, z); the heading is the yaw in radians, 0 along +Z and positive toward +X.

inline constexpr float kMaximumHistorySeconds = 10.0F;
inline constexpr float kDefaultHistorySeconds = 2.0F;
/// The most samples kept, whatever the frame rate.
inline constexpr std::size_t kMaximumHistorySamples = 4096U;

struct HistoryPoint final {
    /// Metres from where the character is now, in the current frame.
    PlanarVector position;
    /// Which way it faced then: a unit vector in the current frame.
    PlanarVector facing{0.0F, 1.0F};
    /// Its velocity then, metres per second, in the frame it had then.
    PlanarVector velocity;
};

class PoseHistory final {
public:
    /// `windowSeconds` is clamped to (0, kMaximumHistorySeconds].
    explicit PoseHistory(float windowSeconds = kDefaultHistorySeconds) noexcept;

    /// Adds the state at `timeSeconds`. A time that does not move forward, or a non-finite value, clears the history
    /// first (a teleport or a restarted clock must not be read as a very fast move); non-finite values are not kept.
    void Record(float timeSeconds, const PlanarVector& worldPosition, float headingRadians);

    void Clear() noexcept;
    [[nodiscard]] std::size_t Size() const noexcept {
        return m_samples.size();
    }
    [[nodiscard]] float WindowSeconds() const noexcept {
        return m_window;
    }
    /// How far back the recorded samples reach, in seconds.
    [[nodiscard]] float Reach() const noexcept;

    /// The character `secondsAgo` before the newest sample (zero or positive). False when the history does not reach
    /// that far back (or is empty), leaving `out` alone.
    [[nodiscard]] bool Sample(float secondsAgo, HistoryPoint& out) const noexcept;

private:
    struct Entry final {
        float time = 0.0F;
        PlanarVector position;
        float heading = 0.0F;
    };
    [[nodiscard]] bool WorldAt(float time, PlanarVector& position, float& heading) const noexcept;

    float m_window;
    std::deque<Entry> m_samples;
};

} // namespace AE::PoseDrive
