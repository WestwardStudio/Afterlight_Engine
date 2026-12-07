// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_traversal_library.h"

#include <algorithm>
#include <limits>
#include <map>

namespace AE::PoseDrive {

namespace {

struct Range final {
    double min = -std::numeric_limits<double>::infinity();
    double max = std::numeric_limits<double>::infinity();
};

/// The range each name of a rule is held to (several conditions on a name are intersected).
[[nodiscard]] std::map<std::string, Range> RangesOf(const TraversalRule& rule) {
    std::map<std::string, Range> ranges;
    for (const TraversalCondition& condition : rule.conditions) {
        Range& range = ranges[condition.name];
        if (condition.hasMin) {
            range.min = std::max(range.min, condition.min);
        }
        if (condition.hasMax) {
            range.max = std::min(range.max, condition.max);
        }
    }
    return ranges;
}

/// Whether what the clip requires leaves room inside the rule: for every number both name, the ranges overlap.
[[nodiscard]] bool Compatible(const std::map<std::string, Range>& rule, const std::vector<MovementCondition>& requirements) {
    for (const MovementCondition& requirement : requirements) {
        const auto found = rule.find(requirement.parameter);
        if (found == rule.end()) {
            continue;
        }
        if (requirement.max < found->second.min || requirement.min > found->second.max) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::string Describe(const std::vector<MovementCondition>& requirements, const std::map<std::string, Range>& rule) {
    for (const MovementCondition& requirement : requirements) {
        const auto found = rule.find(requirement.parameter);
        if (found != rule.end() && (requirement.max < found->second.min || requirement.min > found->second.max)) {
            return requirement.parameter + " " + std::to_string(requirement.min) + ".." + std::to_string(requirement.max);
        }
    }
    return {};
}

} // namespace

std::vector<std::uint8_t> TraversalCoverage::ServingAny(const std::vector<std::size_t>& chosen, const std::size_t clipCount) const {
    std::vector<std::uint8_t> out(clipCount, 0U);
    for (const std::size_t index : chosen) {
        if (index >= rules.size()) {
            continue;
        }
        const std::vector<std::uint8_t>& serving = rules[index].serving;
        for (std::size_t clip = 0U; clip < clipCount && clip < serving.size(); ++clip) {
            out[clip] = static_cast<std::uint8_t>(out[clip] | serving[clip]);
        }
    }
    return out;
}

TraversalCoverage CoverTraversal(const TraversalRules& rules, const LibraryEntry& entry) {
    TraversalCoverage coverage;
    if (entry.database == nullptr) {
        coverage.problems.push_back("no database");
        return coverage;
    }
    const PoseDatabase& database = *entry.database;
    const std::vector<DatabaseClip>& clips = database.Clips();
    const std::vector<std::string>& schemaTags = database.Schema().tags;
    const std::size_t clipCount = clips.size();

    // The tags each clip carries on any of its rows.
    std::vector<std::uint32_t> clipTags(clipCount, 0U);
    for (std::size_t clip = 0U; clip < clipCount && clip < entry.clipFirstRow.size() && clip < entry.clipEndRow.size(); ++clip) {
        for (std::uint32_t row = entry.clipFirstRow[clip]; row < entry.clipEndRow[clip]; ++row) {
            clipTags[clip] |= database.Sample(row).tags;
        }
    }

    // A tag the database does not have is the author's mistake whatever the clips do.
    for (const std::string& line : CheckTraversalTags(rules, schemaTags)) {
        coverage.problems.push_back(line);
    }

    for (std::size_t r = 0U; r < rules.rules.size(); ++r) {
        const TraversalRule& rule = rules.rules[r];
        std::uint32_t mask = 0U;
        for (const std::string& tag : rule.tags) {
            const auto found = std::find(schemaTags.begin(), schemaTags.end(), tag);
            if (found != schemaTags.end()) {
                mask |= 1U << static_cast<std::uint32_t>(found - schemaTags.begin());
            }
        }
        const std::map<std::string, Range> ranges = RangesOf(rule);
        RuleClips covered;
        covered.rule = r;
        covered.ruleId = rule.id;
        covered.serving.assign(clipCount, 0U);
        for (std::size_t clip = 0U; clip < clipCount; ++clip) {
            if ((clipTags[clip] & mask) == 0U || clips[clip].mirrored) {
                continue;
            }
            const std::vector<MovementCondition> empty;
            const std::vector<MovementCondition>& requirements = clip < entry.clipRequirements.size() ? entry.clipRequirements[clip] : empty;
            if (!Compatible(ranges, requirements)) {
                covered.conflicting.push_back(static_cast<std::uint32_t>(clip));
                coverage.problems.push_back("clip \"" + clips[clip].id + "\" is tagged for rule \"" + rule.id + "\" but requires " +
                                            Describe(requirements, ranges) + ", which the rule never allows");
                continue;
            }
            covered.serving[clip] = 1U;
            ++covered.servingCount;
        }
        if (covered.servingCount == 0U) {
            coverage.unserved.push_back(r);
            coverage.problems.push_back("rule \"" + rule.id + "\": no clip can serve it");
        }
        coverage.rules.push_back(std::move(covered));
    }
    return coverage;
}

std::string TraversalLibrary::Set(const TraversalRules& rules) {
    if (std::string problem = ValidateTraversalRules(rules); !problem.empty()) {
        return problem;
    }
    auto entry = std::make_shared<const TraversalRules>(rules);
    const std::lock_guard lock(m_mutex);
    m_sets[rules.id] = std::move(entry);
    return {};
}

bool TraversalLibrary::Remove(const std::string& id) {
    const std::lock_guard lock(m_mutex);
    return m_sets.erase(id) != 0U;
}

std::shared_ptr<const TraversalRules> TraversalLibrary::Find(const std::string& id) const {
    const std::lock_guard lock(m_mutex);
    const auto found = m_sets.find(id);
    return found == m_sets.end() ? nullptr : found->second;
}

std::size_t TraversalLibrary::Count() const {
    const std::lock_guard lock(m_mutex);
    return m_sets.size();
}

std::vector<std::string> TraversalLibrary::Ids() const {
    std::vector<std::string> ids;
    {
        const std::scoped_lock lock(m_mutex);
        ids.reserve(m_sets.size());
        for (const auto& entry : m_sets) {
            ids.push_back(entry.first);
        }
    }
    std::ranges::sort(ids);
    return ids;
}

} // namespace AE::PoseDrive
