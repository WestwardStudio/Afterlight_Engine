// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_interaction_hub.h"
#include "posedrive_pair_sync.h"
#include "posedrive_takedown_contact.h"

#include <memory>
#include <string>
#include <string_view>

namespace AE::PoseDrive {

// One takedown from the moment a row is chosen to the moment both characters are let go. It has three parts: the attacker
// approaches its place until both characters are within the row's tolerances, the pair plays (the leader's clip is the
// clock, see `PairSync`), and it ends: every clip played (the row's `exit` handoffs), an interruption, a lost or pushed
// character (the row's `interrupted` handoffs once the clips had begun) or an approach that never got there (both let
// go). The flow decides; the caller moves the attacker, plays the clips and applies the handoffs, and reads the directives
// each frame. Nothing here starts a ragdoll: a ragdoll handoff is a directive with a world push for the host.

struct TakedownFlowOptions final {
    /// Seconds the attacker has to get into place before the takedown is given up.
    float approachSeconds = 3.0F;
    /// How fast the attacker is brought to its place: metres and radians a second.
    float approachSpeed = 3.0F;
    float approachTurnRate = 6.0F;
    PairSyncOptions sync;
};

enum class FlowState : std::uint8_t {
    /// The attacker is getting into place.
    Approaching,
    /// The clips are playing.
    Playing,
    /// Every clip played.
    Finished,
    /// Ended early: the caller interrupted, a character was lost or pushed away.
    Interrupted,
    /// The approach ran out of time or could not be worked out.
    Aborted,
};

enum class DirectivePhase : std::uint8_t {
    /// Nothing for this character (the victim while the attacker approaches; either after the end).
    None,
    /// The attacker is to be moved to `moveTo`.
    Approach,
    /// The clip plays.
    Play,
    /// The character leaves the takedown: apply `handoff`.
    Handoff,
};

/// What to do with one character this frame.
struct CharacterDirective final {
    std::string character;
    std::string role;
    DirectivePhase phase = DirectivePhase::None;
    /// `Approach`: where the character should be after this frame.
    PlanarPose moveTo;
    /// `Play`: the clip, where it should be, how fast to play it, whether to move it there, and where its root goes.
    std::string clip;
    double clipTime = 0.0;
    float rate = 1.0F;
    bool seek = false;
    bool startClip = false;
    PlanarPose placement;
    /// `Handoff`: what happens to the character, and for the ragdoll the push in the world (the handoff's own push turned
    /// by the character's facing).
    Handoff handoff;
    Math::Vector3 worldImpulse;
};

struct FlowFrame final {
    FlowState state = FlowState::Approaching;
    /// Why it ended early (empty while it runs or when every clip played).
    std::string reason;
    CharacterDirective attacker;
    CharacterDirective victim;
};

class TakedownFlow final {
public:
    struct Started;

    /// Starts the flow of the row `row` of `set` between two characters. `clipDuration` gives the length of the row's
    /// clips. The problem is empty when it started.
    [[nodiscard]] static Started Begin(std::shared_ptr<const TakedownSet> set, std::size_t row, const std::string& attacker, const std::string& victim,
                                       const ClipDurationFn& clipDuration, double now, const TakedownFlowOptions& options = {});

    [[nodiscard]] FlowState State() const noexcept {
        return m_state;
    }
    [[nodiscard]] const TakedownRow& Row() const noexcept {
        return m_set->rows[m_row];
    }
    [[nodiscard]] const std::string& AttackerCharacter() const noexcept {
        return m_attacker;
    }
    [[nodiscard]] const std::string& VictimCharacter() const noexcept {
        return m_victim;
    }

    /// Where a character's clip actually is now (forwarded to the pair once it plays).
    void ReportClipTime(std::string_view character, double clipTime);
    /// A character is gone: the takedown ends.
    void ReportLost(std::string_view character);
    /// Ends the takedown now for the caller's reason.
    void Interrupt(std::string reason);

    /// The directives for `now`, the two characters standing at these poses. The frame that notices the end hands both
    /// characters over once; later frames give the same state and nothing to do.
    [[nodiscard]] FlowFrame Update(double now, const PlanarPose& attackerPose, const PlanarPose& victimPose);

private:
    TakedownFlow() = default;
    [[nodiscard]] FlowFrame End(FlowState state, std::string reason, const PlanarPose& attackerPose, const PlanarPose& victimPose);

    std::shared_ptr<const TakedownSet> m_set;
    std::size_t m_row = 0U;
    std::string m_attacker;
    std::string m_victim;
    double m_attackerSeconds = 0.0;
    double m_victimSeconds = 0.0;
    double m_start = 0.0;
    double m_last = 0.0;
    TakedownFlowOptions m_options;
    FlowState m_state = FlowState::Approaching;
    std::string m_reason;
    bool m_handedOver = false;
    bool m_playedAny = false;
    std::shared_ptr<PairSync> m_sync;
    std::string m_pendingInterrupt;
    bool m_interruptAsked = false;
};

struct TakedownFlow::Started final {
    std::shared_ptr<TakedownFlow> flow;
    std::string problem;
};

} // namespace AE::PoseDrive
