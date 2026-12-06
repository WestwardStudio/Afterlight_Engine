// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_clip.h"

#include <memory>
#include "animation_clip_asset.h"
#include "animation_sequencer.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <unordered_map>

namespace AE::PoseDrive {

namespace test_support {

class AssetClip final : public PoseClip {
public:
    explicit AssetClip(std::shared_ptr<const Asset::AnimationClipAsset> asset) : m_asset(std::move(asset)) {
        std::unordered_map<std::string_view, std::uint32_t> byName;
        for (std::uint32_t i = 0U; i < m_asset->rest.size(); ++i) {
            const Asset::AnimationAssetRestBone& rest = m_asset->rest[i];
            byName.emplace(rest.bone, i);
            ClipBone bone;
            bone.name = rest.bone;
            bone.parent = rest.parent;
            bone.rest = LocalTransform{Math::Vector3{rest.position.x, rest.position.y, rest.position.z},
                                       Math::Quaternion{rest.rotation.x, rest.rotation.y, rest.rotation.z, rest.rotation.w},
                                       Math::Vector3{rest.scale.x, rest.scale.y, rest.scale.z}};
            m_bones.push_back(std::move(bone));
        }
        for (const Asset::AnimationAssetEvent& event : m_asset->events) {
            m_markers.push_back(ClipMarker{event.eventId, event.timeSeconds});
        }
        m_tracks.assign(m_bones.size(), nullptr);
        for (const Asset::AnimationAssetBoneTrack& track : m_asset->bones) {
            const auto found = byName.find(track.bone);
            if (found != byName.end() && !track.samples.empty()) {
                m_tracks[found->second] = &track.samples;
            }
        }
    }

    [[nodiscard]] const std::string& Id() const noexcept override {
        return m_asset->clipId;
    }
    [[nodiscard]] double Duration() const noexcept override {
        return m_asset->durationSeconds;
    }
    [[nodiscard]] bool Skeletal() const noexcept override {
        return m_asset->IsSkeletal();
    }
    [[nodiscard]] bool Conformed() const noexcept override {
        return m_asset->conformed;
    }
    [[nodiscard]] const std::vector<ClipBone>& Bones() const noexcept override {
        return m_bones;
    }
    [[nodiscard]] const std::vector<ClipMarker>& Markers() const noexcept override {
        return m_markers;
    }
    [[nodiscard]] bool SampleLocal(const double timeSeconds, const bool looping, std::vector<LocalTransform>& out) const override {
        const double duration = m_asset->durationSeconds;
        double time = 0.0;
        if (duration > 0.0) {
            time = looping ? std::fmod(std::fmod(timeSeconds, duration) + duration, duration) : std::clamp(timeSeconds, 0.0, duration);
        }
        out.resize(m_bones.size());
        for (std::size_t i = 0U; i < m_bones.size(); ++i) {
            if (m_tracks[i] == nullptr) {
                out[i] = m_bones[i].rest;
                continue;
            }
            const Core::TransformPose pose = Scene::SampleAnimationTrack(*m_tracks[i], time);
            out[i] = LocalTransform{Math::Vector3{pose.position.x, pose.position.y, pose.position.z},
                                    Math::Quaternion{pose.rotation.x, pose.rotation.y, pose.rotation.z, pose.rotation.w},
                                    Math::Vector3{pose.scale.x, pose.scale.y, pose.scale.z}};
        }
        return true;
    }

private:
    std::shared_ptr<const Asset::AnimationClipAsset> m_asset;
    std::vector<ClipMarker> m_markers;
    std::vector<ClipBone> m_bones;
    std::vector<const std::vector<Asset::AnimationAssetSample>*> m_tracks;
};

} // namespace test_support

// An engine animation clip as PoseDrive's runtime sees a clip (the tests make their clips with the engine's assets).
inline std::shared_ptr<const PoseClip> MakeAssetClip(std::shared_ptr<const Asset::AnimationClipAsset> asset) {
    if (asset == nullptr) {
        return nullptr;
    }
    return std::make_shared<test_support::AssetClip>(std::move(asset));
}

} // namespace AE::PoseDrive
