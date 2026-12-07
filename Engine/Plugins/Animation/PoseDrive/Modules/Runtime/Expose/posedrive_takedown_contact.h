// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_pair_group.h"
#include "posedrive_takedown_set.h"

namespace AE::PoseDrive {

// Contact and alignment of a takedown: where the row's clips have to start so the characters touch as the clips were
// made, and how far each character is from there. The anchor is put by the row's `anchor` side (between the two, on the
// attacker or on the victim), each clip root is placed so the clip's own anchor lands on it, and the contacts the pair
// links are brought together by the same correction a running pair uses (the victim, the follower, moves to meet the
// attacker). A row may start at once when both characters are within its tolerances of where their clips want them.

struct TakedownAlignment final {
    /// False when nothing could be worked out (`problem` says why).
    bool valid = false;
    std::string problem;
    /// The world anchor both clips are built around.
    PlanarPose anchor;
    /// Where the root of each character's clip has to be at the start (the character stands there).
    PlanarPose attackerPlace;
    PlanarPose victimPlace;
    /// How far each character is from there: metres on the ground, metres of height, radians of turn.
    PoseGap attackerGap;
    PoseGap victimGap;
    /// Whether each is within the row's tolerances (the ground tolerance also bounds the height).
    bool attackerReady = false;
    bool victimReady = false;
    /// Both are: the row may start now.
    bool ready = false;
    /// Metres the linked contacts are still apart once the victim has been corrected (0 with no link).
    float contactResidual = 0.0F;
};

/// Works out the alignment of `row` for an attacker and a victim standing at these poses. The row must be valid.
[[nodiscard]] TakedownAlignment AlignTakedown(const TakedownRow& row, const PlanarPose& attacker, const PlanarPose& victim);

/// `from` moved toward `to` by at most `maxGround` metres and `maxTurn` radians (the short way round); it arrives and
/// stops there when it is closer than that. The height follows the ground fraction. Used to bring a character to its
/// place a little each frame instead of at once.
[[nodiscard]] PlanarPose StepToward(const PlanarPose& from, const PlanarPose& to, float maxGround, float maxTurn) noexcept;

} // namespace AE::PoseDrive
