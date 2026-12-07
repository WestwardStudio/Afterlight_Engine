// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_library.h"
#include "posedrive_traversal_rules.h"

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace AE::PoseDrive {

// Which clips of a pose database can serve each traversal rule. A clip serves a rule when some pose of it carries one of
// the rule's tags, the host can play it (a mirrored copy cannot be played yet) and what the clip itself requires does
// not contradict the rule: a clip that says it needs `obstacle.height=2..3` is never playable where the rule fits only
// `0.5..1.4`. This is worked out once per database and rule set; the search (T4) only has to check the clips'
// requirements against the numbers of the moment.

struct RuleClips final {
    /// Index of the rule in its set, and its id.
    std::size_t rule = 0U;
    std::string ruleId;
    /// By database clip index, 1 when the clip serves the rule (tagged, playable and not contradicting the rule).
    std::vector<std::uint8_t> serving;
    /// Clips with one of the rule's tags that the rule's own conditions rule out, by database clip index.
    std::vector<std::uint32_t> conflicting;
    /// Number of 1s in `serving`.
    std::size_t servingCount = 0U;
};

struct TraversalCoverage final {
    /// One per rule, in the order of the set.
    std::vector<RuleClips> rules;
    /// Indices of the rules no clip serves.
    std::vector<std::size_t> unserved;
    /// What an author should look at, one line each: a tag the database does not have, a rule no clip serves, a clip whose
    /// requirements contradict the rule it is tagged for.
    std::vector<std::string> problems;

    /// The clips that serve any of the rules in `rules` (by database clip index, 1 or 0), for the search's allowed list.
    [[nodiscard]] std::vector<std::uint8_t> ServingAny(const std::vector<std::size_t>& rules, std::size_t clipCount) const;
};

/// Works out which clips of `entry` serve which rule of `rules`. The rules must be valid.
[[nodiscard]] TraversalCoverage CoverTraversal(const TraversalRules& rules, const LibraryEntry& entry);

/// Rule sets by id. Thread-safe; entries are shared, so a node holding one is not disturbed by a replacement.
class TraversalLibrary final {
public:
    /// Adds or replaces the set under its own id after `ValidateTraversalRules`; the problem, or empty.
    [[nodiscard]] std::string Set(const TraversalRules& rules);
    bool Remove(const std::string& id);
    [[nodiscard]] std::shared_ptr<const TraversalRules> Find(const std::string& id) const;
    [[nodiscard]] std::size_t Count() const;
    /// The ids held, in alphabetical order.
    [[nodiscard]] std::vector<std::string> Ids() const;

private:
    mutable std::mutex m_mutex;
    std::unordered_map<std::string, std::shared_ptr<const TraversalRules>> m_sets;
};

} // namespace AE::PoseDrive
