// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_clip_names.h"
#include "posedrive_takedown_driver.h"

#include <map>
#include <string>
#include <vector>

namespace AE::PoseDrive {

/// The characters of the running game as PoseDrive's takedown driver sees them, over `ae.character.v1`. A character is
/// named by the decimal text of its entity id. The clips a row names (by their name in an animation library) are
/// bound per character with `BindClips`; a character without them cannot play a clip.
class AeCharacterWorld final : public CharacterWorld {
public:
    /// The clips `character` can play by name; replaces what was bound.
    void BindClips(const std::string& character, std::vector<ClipName> names);
    /// The entity a character text names, or false for text that is not a whole decimal number (entity 0 is a valid one).
    [[nodiscard]] static bool ParseEntity(const std::string& character, std::uint64_t& entity) noexcept;

    [[nodiscard]] bool PoseOf(const std::string& character, PlanarPose& pose) override;
    bool Place(const std::string& character, const PlanarPose& pose) override;
    bool PlayClip(const std::string& character, const std::string& clipId, double time, float rate, bool loop, float fadeSeconds) override;
    bool ReleaseClip(const std::string& character, float fadeSeconds) override;
    [[nodiscard]] bool ClipTime(const std::string& character, double& seconds) override;
    /// Whether the host has `ae.ragdoll.v1`; a character without a ragdoll is told apart by `Ragdoll` failing.
    [[nodiscard]] bool CanRagdoll() const noexcept override;
    bool Ragdoll(const std::string& character, const Math::Vector3& worldImpulse, float blendSeconds) override;

private:
    static constexpr std::size_t kMaximumBound = 256U;
    std::map<std::string, std::vector<ClipName>> m_clips;
};

} // namespace AE::PoseDrive
