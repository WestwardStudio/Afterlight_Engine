// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_interaction_search.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace AE::PoseDrive {

PartnerNumbers MeasurePartner(const PlanarPose& leader, const PlanarPose& partner) noexcept {
    const PlanarPose seen = Relative(leader, partner);
    PartnerNumbers numbers;
    numbers.distance = std::hypot(seen.position.x, seen.position.z);
    numbers.height = seen.position.y;
    // A partner on the very same spot has no direction: straight ahead.
    numbers.bearing = numbers.distance > 0.0F ? std::atan2(seen.position.x, seen.position.z) : 0.0F;
    numbers.facing = WrapAngle(partner.yaw - leader.yaw);
    return numbers;
}

bool PartnerNumber(const PartnerNumbers& numbers, const std::string_view name, double& out) noexcept {
    if (name == "partner.distance") {
        out = numbers.distance;
    } else if (name == "partner.height") {
        out = numbers.height;
    } else if (name == "partner.bearing") {
        out = numbers.bearing;
    } else if (name == "partner.facing") {
        out = numbers.facing;
    } else if (name == "partner.angle") {
        out = std::fabs(numbers.bearing);
    } else if (name == "partner.turn") {
        out = std::fabs(numbers.facing);
    } else {
        return false;
    }
    return true;
}

PairSearch SearchPair(const std::span<const std::shared_ptr<const InteractionSet>> sets, const PlanarPose& first,
                      const PlanarPose& second, const bool eitherLeads, const TraversalNumberFn& graphNumbers) {
    PairSearch out;
    if (!Math::IsFinite(first.position) || !Math::IsFinite(second.position) || !std::isfinite(first.yaw) || !std::isfinite(second.yaw)) {
        out.problem = "a pose is not finite";
        return out;
    }
    const PartnerNumbers firstLeads = MeasurePartner(first, second);
    const PartnerNumbers secondLeads = MeasurePartner(second, first);
    for (const std::shared_ptr<const InteractionSet>& set : sets) {
        if (set == nullptr) {
            continue;
        }
        if (set->roles.size() != 2U) {
            out.skipped.push_back("\"" + set->id + "\" has " + std::to_string(set->roles.size()) + " roles; a pair is two");
            continue;
        }
        // The set's start conditions as one rule, so the ranges and margins are those of the traversal rules.
        TraversalRules rules;
        rules.id = set->id;
        rules.rules.push_back(TraversalRule{set->id, set->start, {}});
        const InteractionRole& leaderRole = LeaderOf(*set);
        const InteractionRole& partnerRole = set->roles[0].id == leaderRole.id ? set->roles[1] : set->roles[0];
        for (const bool leads : {true, false}) {
            if (!leads && !eitherLeads) {
                break;
            }
            const PartnerNumbers& measured = leads ? firstLeads : secondLeads;
            const TraversalNumberFn number = [&](const std::string& name, double& value) {
                if (PartnerNumber(measured, name, value)) {
                    return true;
                }
                return graphNumbers && graphNumbers(name, value);
            };
            const TraversalMatches matches = EvaluateTraversalRules(rules, number);
            for (const std::string& missing : matches.missingNumbers) {
                if (std::ranges::find(out.missingNumbers, missing) == out.missingNumbers.end()) {
                    out.missingNumbers.push_back(missing);
                }
            }
            if (!matches.matches.empty()) {
                out.candidates.push_back(PairCandidate{set, matches.matches.front().margin, leads, leaderRole.id, partnerRole.id});
            }
        }
    }
    std::ranges::stable_sort(out.candidates, [](const PairCandidate& a, const PairCandidate& b) {
        if (a.margin != b.margin) {
            return a.margin > b.margin;
        }
        if (a.set->id != b.set->id) {
            return a.set->id < b.set->id;
        }
        return a.firstLeads && !b.firstLeads;
    });
    return out;
}

} // namespace AE::PoseDrive
