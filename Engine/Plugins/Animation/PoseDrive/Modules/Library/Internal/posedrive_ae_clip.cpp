// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_ae_clip.h"

namespace AE::PoseDrive {

namespace {

class ServiceClip final : public PoseClip {
public:
    explicit ServiceClip(ae::Clip clip) : m_clip(std::move(clip)) {
        for (const ae::Clip::Bone& bone : m_clip.Bones()) {
            ClipBone out;
            out.name = bone.name;
            out.parent = bone.parent;
            out.rest = LocalTransform{Math::Vector3{bone.position[0], bone.position[1], bone.position[2]},
                                      Math::Quaternion{bone.rotation[0], bone.rotation[1], bone.rotation[2], bone.rotation[3]},
                                      Math::Vector3{bone.scale[0], bone.scale[1], bone.scale[2]}};
            m_bones.push_back(std::move(out));
        }
        for (const ae::Clip::Event& event : m_clip.Events()) {
            m_markers.push_back(ClipMarker{event.id, event.timeSeconds});
        }
    }

    [[nodiscard]] const std::string& Id() const noexcept override {
        return m_clip.Id();
    }
    [[nodiscard]] double Duration() const noexcept override {
        return m_clip.Duration();
    }
    [[nodiscard]] bool Skeletal() const noexcept override {
        return m_clip.Skeletal();
    }
    [[nodiscard]] bool Conformed() const noexcept override {
        return m_clip.Conformed();
    }
    [[nodiscard]] const std::vector<ClipBone>& Bones() const noexcept override {
        return m_bones;
    }
    [[nodiscard]] const std::vector<ClipMarker>& Markers() const noexcept override {
        return m_markers;
    }
    [[nodiscard]] bool SampleLocal(const double timeSeconds, const bool looping, std::vector<LocalTransform>& out) const override {
        std::vector<AeBoneTransform> raw;
        if (!m_clip.Sample(timeSeconds, looping, raw) || raw.size() != m_bones.size()) {
            return false;
        }
        out.resize(raw.size());
        for (std::size_t i = 0U; i < raw.size(); ++i) {
            out[i] = LocalTransform{Math::Vector3{raw[i].position[0], raw[i].position[1], raw[i].position[2]},
                                    Math::Quaternion{raw[i].rotation[0], raw[i].rotation[1], raw[i].rotation[2], raw[i].rotation[3]},
                                    Math::Vector3{raw[i].scale[0], raw[i].scale[1], raw[i].scale[2]}};
        }
        return true;
    }

private:
    ae::Clip m_clip;
    std::vector<ClipBone> m_bones;
    std::vector<ClipMarker> m_markers;
};

} // namespace

std::shared_ptr<const PoseClip> LoadPoseClip(const std::string& path) {
    ae::Clip clip = ae::Clip::Load(path);
    if (!clip) {
        return nullptr;
    }
    return std::make_shared<ServiceClip>(std::move(clip));
}

} // namespace AE::PoseDrive
