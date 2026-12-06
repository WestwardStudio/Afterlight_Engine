// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_clip.h"
#include "posedrive_interaction_set.h"

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace AE::PoseDrive {

// Checks an interaction set against the clips its roles play, and says what is wrong in words, one line per problem.
// `ValidateInteractionSet` only reads the set; this reads the clips too: whether they exist and can be sampled, whether
// the roles' clips last about the same, whether each contact lies on the character (near a bone of the skeleton at some
// moment of the clip) and whether the contacts that are linked can meet at all when the roles' anchors coincide.

struct PairingOptions final {
    /// The most the roles' clips may differ in length from the leader's, in seconds.
    double durationTolerance = 0.1;
    /// The farthest a contact may be from the skeleton (its nearest bone segment) at its nearest moment, in metres.
    float contactReach = 0.35F;
    /// The farthest two linked contacts may be apart when the roles' anchors are put on one place, in metres.
    float linkGap = 0.6F;
    /// How many moments of each clip are sampled (the two ends included); at least 2.
    std::size_t samples = 24U;
};

struct PairingProblem final {
    enum class Kind : std::uint8_t { Clip, Duration, Contact, Link };
    Kind kind = Kind::Clip;
    /// The role it is about (the first role of a link).
    std::string role;
    std::string text;
};

/// The clip with that id, or null when there is none.
using PairingClipFn = std::function<const PoseClip*(const std::string& clipId)>;

/// The problems of `set` (which must be valid) given the clips `clips` finds; none means the pairing is sound.
[[nodiscard]] std::vector<PairingProblem> CheckPairing(const InteractionSet& set, const PairingClipFn& clips,
                                                       const PairingOptions& options = {});

} // namespace AE::PoseDrive
