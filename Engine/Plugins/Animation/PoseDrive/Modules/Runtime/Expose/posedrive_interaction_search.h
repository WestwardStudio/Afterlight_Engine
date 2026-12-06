// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_interaction_set.h"

#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace AE::PoseDrive {

// Which interaction sets fit two characters standing where they are. The numbers about the partner are measured from
// the leader's pose to the partner's (`partner.distance`, `partner.height`, `partner.bearing`, `partner.facing`; see
// `IsPartnerName`), every other number a start condition names comes from the graph, and a set fits when all of its start
// conditions hold. A set with no start conditions always fits. Nothing here knows what an interaction is: the sets are
// the author's data.

/// The numbers about a partner, measured from the leader's pose.
struct PartnerNumbers final {
    /// Metres on the ground between the two.
    float distance = 0.0F;
    /// The partner's height above the leader (negative: below).
    float height = 0.0F;
    /// Where the partner is, relative to the way the leader faces, in radians: 0 straight ahead, positive toward the
    /// leader's right (+X when the leader faces +Z), at most pi either way.
    float bearing = 0.0F;
    /// The way the partner faces, relative to the leader, in radians (0: the same way, pi: toward each other's faces).
    float facing = 0.0F;
};
[[nodiscard]] PartnerNumbers MeasurePartner(const PlanarPose& leader, const PlanarPose& partner) noexcept;
/// The value of a `partner.*` number by name (`partner.angle` and `partner.turn` are the sizes of the bearing and the
/// facing); false when the name is not one.
[[nodiscard]] bool PartnerNumber(const PartnerNumbers& numbers, std::string_view name, double& out) noexcept;

/// A set that fits, and who plays what.
struct PairCandidate final {
    std::shared_ptr<const InteractionSet> set;
    /// How far inside its ranges the situation is (the smallest distance from any number to its nearest limit, in that
    /// number's own unit); infinite for a set with no start conditions. A bigger margin is a more comfortable fit.
    double margin = 0.0;
    /// True when the first character is the leader (it plays the leader's role and the second plays the other).
    bool firstLeads = true;
    std::string leaderRole;
    std::string partnerRole;
};

struct PairSearch final {
    /// The sets that fit, the most comfortable first (a tie: the lower set id, then the first character leading).
    std::vector<PairCandidate> candidates;
    /// Numbers a start condition needed that the graph did not give (those sets did not fit), each once.
    std::vector<std::string> missingNumbers;
    /// Sets left out, one line each: a pair is two characters, so a set with another number of roles is not considered.
    std::vector<std::string> skipped;
    /// Set when a pose is not finite: nothing can be measured and nothing fits.
    std::string problem;
};

/// `eitherLeads`: the set is also tried with the second character as the leader (the numbers measured the other way
/// round); otherwise only the first leads. `graphNumbers` gives the numbers that are not `partner.*`, or may be empty.
[[nodiscard]] PairSearch SearchPair(std::span<const std::shared_ptr<const InteractionSet>> sets, const PlanarPose& first,
                                    const PlanarPose& second, bool eitherLeads, const TraversalNumberFn& graphNumbers);

} // namespace AE::PoseDrive
