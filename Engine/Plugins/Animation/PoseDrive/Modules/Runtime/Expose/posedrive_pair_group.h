// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_interaction_set.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace AE::PoseDrive {

// The characters that act together. A group is one interaction set being played: who plays which role, when it started,
// where in the world its anchor is, and from that where each role's clip has to be put. Every role's clip is placed so
// its own anchor lands on the one world anchor; the contacts the set links are then brought together by moving the
// followers a little (the leader keeps its place), the offset being worked off over the set's correction window. A group
// ends when the longest of its clips has played. It knows nothing of the engine: the caller says how long each clip is
// and reads back where to put each character.

/// Who plays a role and how long the role's clip is.
struct GroupMember final {
    std::string role;
    /// The character that plays it (any id the caller uses; distinct in a group).
    std::string character;
    /// Seconds the role's clip lasts.
    double duration = 0.0;
};

/// A good world anchor for two characters: the middle of the two, facing from the leader toward the partner (the
/// leader's own facing when they stand on one spot).
[[nodiscard]] PlanarPose AnchorBetween(const PlanarPose& leader, const PlanarPose& partner) noexcept;

class PairGroup final {
public:
    struct Started;

    /// Starts the set with `members` (every role of the set exactly once, distinct characters, a finite positive
    /// duration each) around `worldAnchor` at `startTime`. The problem is empty when it started.
    [[nodiscard]] static Started Start(std::shared_ptr<const InteractionSet> set, std::vector<GroupMember> members,
                                       const PlanarPose& worldAnchor, double startTime);

    [[nodiscard]] const InteractionSet& Set() const noexcept {
        return *m_set;
    }
    [[nodiscard]] const std::vector<GroupMember>& Members() const noexcept {
        return m_members;
    }
    [[nodiscard]] const PlanarPose& WorldAnchor() const noexcept {
        return m_anchor;
    }
    [[nodiscard]] double StartTime() const noexcept {
        return m_start;
    }
    /// The member that plays `role`, or null.
    [[nodiscard]] const GroupMember* MemberOfRole(std::string_view role) const noexcept;
    /// The member that is `character`, or null.
    [[nodiscard]] const GroupMember* MemberOfCharacter(std::string_view character) const noexcept;

    /// How far through its clip a role is at `now`, 0 to 1 (0 before the start, 1 once its clip has played); 0 for a
    /// role the group does not have.
    [[nodiscard]] float Progress(std::string_view role, double now) const noexcept;
    /// Seconds into the group at `now` (0 before the start).
    [[nodiscard]] double Elapsed(double now) const noexcept;
    /// Seconds the group lasts: that of its longest clip.
    [[nodiscard]] double Duration() const noexcept {
        return m_duration;
    }
    /// True once the longest clip has played.
    [[nodiscard]] bool Finished(double now) const noexcept;

    /// Where the root of the role's clip is at `now`: the place its anchor puts it, moved by the correction as far as
    /// the window has come. A role the group does not have gets the origin.
    [[nodiscard]] PlanarPose Placement(std::string_view role, double now) const noexcept;
    /// Where the role's clip root is before any correction.
    [[nodiscard]] PlanarPose BasePlacement(std::string_view role) const noexcept;
    /// How far the linked contacts of a follower are from the leader's once the correction is all applied, metres (the
    /// weighted root mean square; 0 for the leader, for a role with no link to the leader, or one the group lacks).
    [[nodiscard]] float Residual(std::string_view role) const noexcept;
    /// Links that could not be corrected, one line each: those between two followers (only the leader keeps its
    /// place, so there is nothing to bring them to).
    [[nodiscard]] const std::vector<std::string>& Uncorrected() const noexcept {
        return m_uncorrected;
    }

private:
    struct Slot final {
        std::string role;
        PlanarPose base;
        PlanarPose correction;
        float residual = 0.0F;
    };

    PairGroup() = default;
    [[nodiscard]] const Slot* FindSlot(std::string_view role) const noexcept;

    std::shared_ptr<const InteractionSet> m_set;
    std::vector<GroupMember> m_members;
    std::vector<Slot> m_slots;
    std::vector<std::string> m_uncorrected;
    PlanarPose m_anchor;
    double m_start = 0.0;
    double m_duration = 0.0;
};

struct PairGroup::Started final {
    /// Present when it started.
    std::shared_ptr<const PairGroup> group;
    std::string problem;
};

} // namespace AE::PoseDrive
