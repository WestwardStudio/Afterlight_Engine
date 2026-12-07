// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_pair_group.h"

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace AE::PoseDrive {

// Keeps the clocks of a pair's roles together and decides when the pair ends. Each frame the caller says where each
// role's clip actually is (and, if it wants the pair to break when a character is pushed away, where the character is);
// `PairSync` says where each clip should be and how fast to play it so the followers catch up with the leader, or that
// the pair has ended and every character is let go. It decides; the caller plays the clips.

struct PairSyncOptions final {
    /// A follower that is off by one second plays this much faster or slower to catch up in `catchUpSeconds`.
    float catchUpSeconds = 0.3F;
    /// The most a follower's play speed is changed (0.2: between 0.8 and 1.2 times).
    float maxRateChange = 0.2F;
    /// A follower further off than this many seconds is not hurried: its clip is moved to where it should be.
    double jumpLag = 0.6;
    /// Seconds each character takes to leave the pair when it ends.
    float exitBlend = 0.25F;
    /// A character that stands further than this many metres from where the pair puts it breaks the pair; 0: never.
    float breakDistance = 0.0F;
};

enum class PairState : std::uint8_t {
    Running,
    /// Every clip has played.
    Finished,
    /// Ended early: a character was lost, pushed away or the caller interrupted.
    Interrupted,
};

/// What to do with one role's character this frame.
struct RoleDirective final {
    std::string role;
    std::string character;
    /// Where the role's clip should be, seconds into it (held at its end when the clip is shorter than the leader's).
    double clipTime = 0.0;
    /// How fast to play it (1: as authored).
    float rate = 1.0F;
    /// True when the clip is to be moved to `clipTime` rather than hurried to it.
    bool seek = false;
    /// True when the character leaves the pair (the pair has ended): blend out over `blend` seconds.
    bool release = false;
    float blend = 0.0F;
    /// Where the pair puts the clip's root now (the group's placement).
    PlanarPose placement;
};

struct SyncStep final {
    PairState state = PairState::Running;
    /// Why it ended (empty while running or when every clip played).
    std::string reason;
    /// One per role while running, and once, with `release`, in the step that ends it; empty after that.
    std::vector<RoleDirective> roles;
};

class PairSync final {
public:
    explicit PairSync(std::shared_ptr<const PairGroup> group, const PairSyncOptions& options = {});

    /// Where a role's clip actually is now; a role not reported follows the pair's own clock.
    void ReportClipTime(std::string_view role, double clipTime);
    /// Where a role's character actually stands (only used when `breakDistance` is set).
    void ReportPose(std::string_view role, const PlanarPose& pose);
    /// A role's character is gone (removed, dead, no longer there): the pair ends.
    void ReportLost(std::string_view role);
    /// Ends the pair now for a reason of the caller's (hit, a graph condition, the player's input).
    void Interrupt(std::string reason);

    [[nodiscard]] PairState State() const noexcept {
        return m_state;
    }
    [[nodiscard]] const PairGroup& Group() const noexcept {
        return *m_group;
    }

    /// The directives for `now`. Once the pair has ended the step that notices it releases every character and later
    /// steps give the same state and nothing to do.
    [[nodiscard]] SyncStep Step(double now);

private:
    [[nodiscard]] std::vector<RoleDirective> Release(double now) const;

    std::shared_ptr<const PairGroup> m_group;
    PairSyncOptions m_options;
    std::map<std::string, double, std::less<>> m_clipTimes;
    std::map<std::string, PlanarPose, std::less<>> m_poses;
    PairState m_state = PairState::Running;
    std::string m_reason;
    bool m_released = false;
};

} // namespace AE::PoseDrive
