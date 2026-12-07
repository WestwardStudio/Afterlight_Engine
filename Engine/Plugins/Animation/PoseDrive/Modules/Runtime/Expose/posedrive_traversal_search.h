// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_obstacle_shape.h"
#include "posedrive_traversal_library.h"
#include "posedrive_traversal_rules.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace AE::PoseDrive {

// Turns what the rays measured into a limit on the search. The rules (data) say which numbers a traversal fits; the
// coverage (worked out once per database) says which clips serve each rule; this joins them with the clips' own
// requirements of the moment. The result is the list of clips the search may choose from while a traversal is on, and
// the rules that made it, best fit first. It decides nothing about which pose is best: that stays with the search.

struct TraversalPlan final {
    /// A traversal is on: `allowed` holds at least one clip and the search is limited to them.
    bool active = false;
    /// Rules that fit and have a playable clip, the most comfortable fit first.
    std::vector<TraversalMatch> usable;
    /// Rules that fit but have no clip that can be played now, by id (the author's data has a hole there).
    std::vector<std::string> unplayable;
    /// By database clip index: 1 when the clip serves a usable rule and can be played now.
    std::vector<std::uint8_t> allowed;
    /// Numbers a rule needed that the caller did not have.
    std::vector<std::string> missingNumbers;
    /// One line for the node's decision text: which rules, or why none.
    std::string note;
};

/// Decides whether a traversal is on. `number` gives every number a rule may read (shape, environment, graph);
/// `feasible` says whether a clip's own requirements hold (empty: all do); `clipCount` is the database's clip count.
[[nodiscard]] TraversalPlan PlanTraversal(const TraversalRules& rules, const TraversalCoverage& coverage, const TraversalNumberFn& number,
                                          const std::function<bool(std::uint32_t clip)>& feasible, std::size_t clipCount);

/// A number source that answers the shape's names (`obstacle.*`, `gap.*`) from `shape` and everything else from `other`
/// (which may be empty). `shape` is copied.
[[nodiscard]] TraversalNumberFn ShapeNumbers(const SurroundingShape& shape, TraversalNumberFn other);

} // namespace AE::PoseDrive
