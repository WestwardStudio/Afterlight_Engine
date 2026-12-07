// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

// A clip made of plain data, for tests of PoseDrive's runtime: it needs nothing of the engine. Bones follow tracks of
// keyframes (linear between them, held outside); a bone without a track keeps its rest transform.

#include "posedrive_clip.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace AE::PoseDrive::Testing {

struct RestBone final {
    std::string bone;
    std::int32_t parent = -1;
    Math::Vector3 position;
    Math::Quaternion rotation;
    Math::Vector3 scale{1.0F, 1.0F, 1.0F};
};

struct Key final {
    double time = 0.0;
    LocalTransform pose;
};

struct Track final {
    std::string bone;
    std::vector<Key> samples;
};

class PlainClip final : public PoseClip {
public:
    std::string clipId;
    double durationSeconds = 0.0;
    bool conformed = true;
    std::vector<RestBone> rest;
    std::vector<Track> bones;
    std::vector<ClipMarker> markers;
    std::vector<ClipCurve> curves;

    [[nodiscard]] const std::vector<ClipMarker>& Markers() const noexcept override {
        return markers;
    }
    [[nodiscard]] const std::vector<ClipCurve>& Curves() const noexcept override {
        return curves;
    }
    [[nodiscard]] const std::string& Id() const noexcept override {
        return clipId;
    }
    [[nodiscard]] double Duration() const noexcept override {
        return durationSeconds;
    }
    [[nodiscard]] bool Skeletal() const noexcept override {
        return !bones.empty();
    }
    [[nodiscard]] bool Conformed() const noexcept override {
        return conformed;
    }
    [[nodiscard]] const std::vector<ClipBone>& Bones() const noexcept override {
        m_bones.clear();
        for (const RestBone& r : rest) {
            m_bones.push_back(ClipBone{r.bone, r.parent, LocalTransform{r.position, r.rotation, r.scale}});
        }
        return m_bones;
    }
    [[nodiscard]] bool SampleLocal(const double timeSeconds, const bool looping, std::vector<LocalTransform>& out) const override {
        double time = 0.0;
        if (durationSeconds > 0.0) {
            time = looping ? std::fmod(std::fmod(timeSeconds, durationSeconds) + durationSeconds, durationSeconds)
                           : std::clamp(timeSeconds, 0.0, durationSeconds);
        }
        out.clear();
        for (const RestBone& r : rest) {
            LocalTransform pose{r.position, r.rotation, r.scale};
            for (const Track& track : bones) {
                if (track.bone == r.bone && !track.samples.empty()) {
                    pose = Sample(track, time);
                }
            }
            out.push_back(pose);
        }
        return true;
    }

private:
    [[nodiscard]] static LocalTransform Sample(const Track& track, const double time) {
        const std::vector<Key>& keys = track.samples;
        if (time <= keys.front().time) {
            return keys.front().pose;
        }
        if (time >= keys.back().time) {
            return keys.back().pose;
        }
        std::size_t next = 1U;
        while (keys[next].time < time) {
            ++next;
        }
        const Key& a = keys[next - 1U];
        const Key& b = keys[next];
        const float t = static_cast<float>((time - a.time) / (b.time - a.time));
        const auto lerp = [t](const float x, const float y) { return x + (y - x) * t; };
        LocalTransform out;
        out.position = {lerp(a.pose.position.x, b.pose.position.x), lerp(a.pose.position.y, b.pose.position.y),
                        lerp(a.pose.position.z, b.pose.position.z)};
        out.scale = {lerp(a.pose.scale.x, b.pose.scale.x), lerp(a.pose.scale.y, b.pose.scale.y),
                     lerp(a.pose.scale.z, b.pose.scale.z)};
        Math::Quaternion q{lerp(a.pose.rotation.x, b.pose.rotation.x), lerp(a.pose.rotation.y, b.pose.rotation.y),
                           lerp(a.pose.rotation.z, b.pose.rotation.z), lerp(a.pose.rotation.w, b.pose.rotation.w)};
        const float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        if (length > 0.0F) {
            q = {q.x / length, q.y / length, q.z / length, q.w / length};
        }
        out.rotation = q;
        return out;
    }

    mutable std::vector<ClipBone> m_bones;
};

} // namespace AE::PoseDrive::Testing
