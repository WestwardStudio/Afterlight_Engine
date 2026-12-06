// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_takedown_driver.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace AE::PoseDrive {

/// A world of two characters that stand where they were put, play what they are asked and say what was done to them.
class FakeCharacterWorld final : public CharacterWorld {
public:
    struct Played final {
        std::string character;
        std::string clip;
        double time = 0.0;
        float rate = 1.0F;
        float fade = 0.0F;
    };

    bool PoseOf(const std::string& character, PlanarPose& pose) override {
        const auto found = poses.find(character);
        if (found == poses.end()) {
            return false;
        }
        pose = found->second;
        return true;
    }
    bool Place(const std::string& character, const PlanarPose& pose) override {
        if (refusePlacing) {
            return false;
        }
        poses[character] = pose;
        ++places;
        return true;
    }
    bool PlayClip(const std::string& character, const std::string& clip, const double time, const float rate, bool, const float fade) override {
        if (clip == unplayable) {
            return false;
        }
        played.push_back(Played{character, clip, time, rate, fade});
        clipTimes[character] = time;
        return true;
    }
    bool ReleaseClip(const std::string& character, const float fade) override {
        released.push_back({character, fade});
        clipTimes.erase(character);
        return true;
    }
    bool ClipTime(const std::string& character, double& seconds) override {
        const auto found = clipTimes.find(character);
        if (found == clipTimes.end()) {
            return false;
        }
        seconds = found->second;
        return true;
    }
    bool CanRagdoll() const noexcept override {
        return ragdollAvailable;
    }
    bool Ragdoll(const std::string& character, const Math::Vector3& impulse, const float blend) override {
        ragdolled.push_back({character, impulse});
        static_cast<void>(blend);
        return true;
    }

    /// Time passes: every clip that plays moves on.
    void Advance(const double dt) {
        for (auto& [character, time] : clipTimes) {
            time += dt;
        }
    }

    std::map<std::string, PlanarPose> poses;
    std::map<std::string, double> clipTimes;
    std::vector<Played> played;
    std::vector<std::pair<std::string, float>> released;
    std::vector<std::pair<std::string, Math::Vector3>> ragdolled;
    std::string unplayable;
    bool refusePlacing = false;
    bool ragdollAvailable = false;
    int places = 0;
};

} // namespace AE::PoseDrive
