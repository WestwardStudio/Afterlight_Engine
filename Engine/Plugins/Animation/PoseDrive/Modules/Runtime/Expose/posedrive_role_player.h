// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_interaction_library.h"
#include "posedrive_pose_search_node.h"
#include "posedrive_takedown_set.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace AE::PoseDrive {

// What one character plays in an interaction, as the animation graph sees it. The graph can only read numbers and play a
// clip, so a role is driven by three graph numbers that the game code writes from what the hub or the flow said (their
// directives: whether the clip is on, where in it, how fast): `<parameters>.active`, `<parameters>.time` and
// `<parameters>.rate`. The role player plays the role's clip when `active` is on, puts it where `time` says, brings it
// back when it drifts, and follows `rate`. It never moves the character: placing the root is the host's (see Audit §21).

/// The graph node type that plays a role.
inline constexpr std::string_view kInteractionRoleNodeType = "posedrive.interaction_role";

struct RoleSettings final {
    /// The interaction set and the role in it this node plays.
    std::string set;
    std::string role;
    /// The start of the names of the graph numbers (`<parameters>.active`, `.time`, `.rate`).
    std::string parameters = "interaction";
    /// How far (seconds) the clip may be from `time` before it is put back.
    float driftSeconds = 0.12F;
    /// The blend when the clip starts; a correction in the middle of the clip cuts.
    float fadeSeconds = 0.15F;
    [[nodiscard]] bool operator==(const RoleSettings&) const noexcept = default;
};

/// The guid of a clip by the id the role names, or 0 when it is not known.
using ClipByName = std::function<ClipGuid(const std::string&)>;

/// Why the settings cannot be used (empty: they can): the set is not in the library, has no such role, the role's clip is
/// not known, or a number is out of range or the names are empty.
[[nodiscard]] std::string ValidateRoleSettings(const RoleSettings& settings, const InteractionLibrary& library, const ClipByName& clipOf);

/// The graph node type that plays one side of a takedown row.
inline constexpr std::string_view kTakedownRoleNodeType = "posedrive.takedown_role";

/// One side of a takedown row: the row names its attacker and victim roles, and the node says which of the two it plays,
/// so the victim's graph needs no animation of its own, only this node.
struct TakedownRoleSettings final {
    std::string set;
    std::string row;
    /// "attacker" or "victim".
    std::string side;
    /// The start of the graph number names (`<parameters>.active`, `.time`, `.rate`).
    std::string parameters = "takedown";
    float driftSeconds = 0.12F;
    float fadeSeconds = 0.15F;
};

struct ResolvedRole final {
    /// Why the side cannot be played (empty: it can).
    std::string problem;
    /// The settings and clip to make a `RolePlayer` of.
    RoleSettings settings;
    ClipGuid clip = 0U;
};
/// Finds the set, the row and the role of the side in the library and the clip of the role by `clipOf`.
[[nodiscard]] ResolvedRole ResolveTakedownRole(const TakedownRoleSettings& settings, const TakedownLibrary& library, const ClipByName& clipOf);

struct RoleInput final {
    bool playing = false;
    ClipGuid playingClip = 0U;
    double playingTimeSeconds = 0.0;
    /// A graph number by name, false when the graph has none.
    std::function<bool(const std::string&, double&)> numberParameter;
};

class RolePlayer final {
public:
    /// `clip` is the role's clip, already resolved.
    RolePlayer(RoleSettings settings, ClipGuid clip);
    /// A change to play, or none to carry on.
    [[nodiscard]] std::optional<Playback> Step(const RoleInput& input);
    /// Why the node does what it does, for tools.
    [[nodiscard]] std::string Explain() const;

private:
    RoleSettings m_settings;
    ClipGuid m_clip = 0U;
    bool m_active = false;
    bool m_hasTime = false;
    double m_lastTime = 0.0;
    double m_rate = 1.0;
    double m_sentRate = 1.0;
    std::string m_note;
};

} // namespace AE::PoseDrive
