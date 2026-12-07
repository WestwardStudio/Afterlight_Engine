// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_takedown_set.h"

#include <memory>
#include <span>
#include <string>
#include <vector>

namespace AE::PoseDrive {

// Which takedown rows fit the character that acts and the one acted on, standing where they are. The numbers about the
// victim are measured from the attacker's pose (`partner.*`, see `PartnerNumbers`), every other number a row's start
// conditions name comes from the graph, and a row fits when all of its start conditions hold. The attacker always leads:
// the character acted on never picks the row. What front, rear and side are is the author's ranges (for instance a rear
// row has a small `partner.turn`, the victim facing away, and a front row a large one), never a name in code.

struct TakedownCandidate final {
    /// The set that holds the row (kept alive by the candidate).
    std::shared_ptr<const TakedownSet> set;
    /// Index of the row in the set.
    std::size_t row = 0U;
    /// How far inside its ranges the situation is (the smallest distance from any number to its nearest limit, in that
    /// number's own unit); infinite for a row with no start conditions.
    double margin = 0.0;
    [[nodiscard]] const TakedownRow& Row() const noexcept {
        return set->rows[row];
    }
};

struct TakedownSearch final {
    /// The rows that fit, the most comfortable first (a tie: the lower row id, then the earlier set).
    std::vector<TakedownCandidate> candidates;
    /// Numbers a row needed that the graph did not give (those rows did not fit), each once.
    std::vector<std::string> missingNumbers;
    /// Set when a pose is not finite: nothing can be measured and nothing fits.
    std::string problem;
};

[[nodiscard]] TakedownSearch SearchTakedown(std::span<const std::shared_ptr<const TakedownSet>> sets, const PlanarPose& attacker,
                                            const PlanarPose& victim, const TraversalNumberFn& graphNumbers);

} // namespace AE::PoseDrive
