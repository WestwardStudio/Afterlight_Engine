// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_character_world.h"

#include "ae_plugin.hpp"

#include <charconv>
#include <utility>

namespace AE::PoseDrive {

bool AeCharacterWorld::ParseEntity(const std::string& character, std::uint64_t& entity) noexcept {
    if (character.empty()) {
        return false;
    }
    std::uint64_t value = 0U;
    const char* end = character.data() + character.size();
    const auto [stop, error] = std::from_chars(character.data(), end, value);
    if (error != std::errc{} || stop != end) {
        return false;
    }
    entity = value;
    return true;
}

void AeCharacterWorld::BindClips(const std::string& character, std::vector<ClipName> names) {
    if (m_clips.size() >= kMaximumBound && m_clips.find(character) == m_clips.end()) {
        // Characters come and go; the oldest bindings are of ones that finished long ago.
        m_clips.erase(m_clips.begin());
    }
    m_clips[character] = std::move(names);
}

bool AeCharacterWorld::PoseOf(const std::string& character, PlanarPose& pose) {
    std::uint64_t entity = 0U;
    if (!ParseEntity(character, entity)) {
        return false;
    }
    const std::optional<ae::CharacterPose> found = ae::GetCharacterPose(entity);
    if (!found) {
        return false;
    }
    pose.position = Math::Vector3{found->position[0], found->position[1], found->position[2]};
    pose.yaw = found->yaw;
    return true;
}

bool AeCharacterWorld::Place(const std::string& character, const PlanarPose& pose) {
    std::uint64_t entity = 0U;
    if (!ParseEntity(character, entity)) {
        return false;
    }
    const std::optional<ae::CharacterPose> current = ae::GetCharacterPose(entity);
    if (!current) {
        return false;
    }
    ae::CharacterPose target;
    target.position[0] = pose.position.x;
    target.position[1] = current->position[1];
    target.position[2] = pose.position.z;
    target.yaw = pose.yaw;
    return ae::SetCharacterPose(entity, target) == AE_OK;
}

bool AeCharacterWorld::PlayClip(const std::string& character, const std::string& clipId, const double time, const float rate, const bool loop,
                                const float fadeSeconds) {
    std::uint64_t entity = 0U;
    const auto bound = m_clips.find(character);
    if (!ParseEntity(character, entity) || bound == m_clips.end()) {
        return false;
    }
    const std::uint64_t clip = ClipOfName(bound->second, clipId);
    return clip != 0U && ae::PlayCharacterClip(entity, clip, time, rate, loop, fadeSeconds) == AE_OK;
}

bool AeCharacterWorld::ReleaseClip(const std::string& character, const float fadeSeconds) {
    std::uint64_t entity = 0U;
    return ParseEntity(character, entity) && ae::ReleaseCharacterClip(entity, fadeSeconds) == AE_OK;
}

bool AeCharacterWorld::ClipTime(const std::string& character, double& seconds) {
    std::uint64_t entity = 0U;
    if (!ParseEntity(character, entity)) {
        return false;
    }
    const std::optional<ae::CharacterClipState> state = ae::GetCharacterClipState(entity);
    if (!state || !state->active) {
        return false;
    }
    seconds = state->timeSeconds;
    return true;
}

bool AeCharacterWorld::CanRagdoll() const noexcept {
    return ae::Plugin::Ragdoll() != nullptr;
}

bool AeCharacterWorld::Ragdoll(const std::string& character, const Math::Vector3& worldImpulse, float) {
    std::uint64_t entity = 0U;
    if (!ParseEntity(character, entity) || !ae::HasRagdoll(entity)) {
        return false;
    }
    // The body's blend into the physics is the ragdoll's own (its component settings), not a per-call time.
    const float velocity[3] = {worldImpulse.x, worldImpulse.y, worldImpulse.z};
    return ae::ActivateRagdoll(entity, velocity) == AE_OK;
}

} // namespace AE::PoseDrive
