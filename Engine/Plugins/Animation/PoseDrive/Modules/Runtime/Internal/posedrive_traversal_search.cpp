// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_traversal_search.h"

#include <algorithm>

namespace AE::PoseDrive {

TraversalPlan PlanTraversal(const TraversalRules& rules, const TraversalCoverage& coverage, const TraversalNumberFn& number,
                            const std::function<bool(std::uint32_t clip)>& feasible, const std::size_t clipCount) {
    TraversalPlan plan;
    plan.allowed.assign(clipCount, 0U);
    TraversalMatches matches = EvaluateTraversalRules(rules, number);
    plan.missingNumbers = std::move(matches.missingNumbers);
    if (matches.matches.empty()) {
        plan.note = "no traversal rule fits here";
        return plan;
    }
    std::stable_sort(matches.matches.begin(), matches.matches.end(),
                     [](const TraversalMatch& a, const TraversalMatch& b) { return a.margin > b.margin; });
    for (const TraversalMatch& match : matches.matches) {
        bool playable = false;
        if (match.rule < coverage.rules.size()) {
            const RuleClips& clips = coverage.rules[match.rule];
            for (std::size_t clip = 0U; clip < clips.serving.size() && clip < clipCount; ++clip) {
                if (clips.serving[clip] == 0U || (feasible && !feasible(static_cast<std::uint32_t>(clip)))) {
                    continue;
                }
                plan.allowed[clip] = 1U;
                playable = true;
            }
        }
        if (playable) {
            plan.usable.push_back(match);
        } else {
            plan.unplayable.push_back(match.id);
        }
    }
    plan.active = !plan.usable.empty();
    if (plan.active) {
        plan.note = "traversal " + plan.usable.front().id;
        if (plan.usable.size() > 1U) {
            plan.note += " (+" + std::to_string(plan.usable.size() - 1U) + " more)";
        }
    } else {
        plan.note = "the traversal rule \"" + plan.unplayable.front() + "\" fits but no clip can play it here";
    }
    return plan;
}

TraversalNumberFn ShapeNumbers(const SurroundingShape& shape, TraversalNumberFn other) {
    return [shape, other = std::move(other)](const std::string& name, double& out) {
        if (IsShapeName(name)) {
            return ShapeValue(shape, name, out);
        }
        return other && other(name, out);
    };
}

} // namespace AE::PoseDrive
