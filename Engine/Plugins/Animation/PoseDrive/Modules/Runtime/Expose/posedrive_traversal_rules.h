// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace AE::PoseDrive {

// Traversal rules say WHEN a way of getting past something is possible, as data. A rule is a name the game chooses
// ("vault", "mantle", "crawl", "step-over", anything), the situations it fits (ranges of the numbers the shape probes
// and environment probes measure, or any number the graph supplies) and the pose tags that serve it. Nothing here knows
// what a vault is or how high one can be: "vault" is a row whose obstacle height range the author wrote down. Several
// rules can fit at once (a low wall may be vaulted, mounted or stepped over); the search ranks them. The file is
// `.aetraversal`.

inline constexpr std::uint32_t kTraversalSchemaVersion = 1U;
inline constexpr std::size_t kMaximumTraversalRules = 256U;
inline constexpr std::size_t kMaximumRuleConditions = 16U;
inline constexpr std::size_t kMaximumRuleTags = 32U;
inline constexpr std::size_t kMaximumTraversalFileBytes = 1024U * 1024U;

/// A named number that must lie inside a range, inclusive. At least one end is given; a missing end is open.
struct TraversalCondition final {
    /// An `obstacle.*` or `gap.*` shape number, an `env.*` probe number, or any number parameter of the graph.
    std::string name;
    bool hasMin = false;
    double min = 0.0;
    bool hasMax = false;
    double max = 0.0;
    [[nodiscard]] bool operator==(const TraversalCondition&) const noexcept = default;
};

struct TraversalRule final {
    std::string id;
    /// All of them must hold for the rule to fit.
    std::vector<TraversalCondition> conditions;
    /// The pose tags that serve the rule: a clip carrying any of them can be played for it.
    std::vector<std::string> tags;
    [[nodiscard]] bool operator==(const TraversalRule&) const noexcept = default;
};

struct TraversalRules final {
    std::string id;
    std::vector<TraversalRule> rules;
    [[nodiscard]] bool operator==(const TraversalRules&) const noexcept = default;
};

enum class TraversalCode : std::uint8_t {
    Valid = 0,
    FileTooLarge,
    ParseError,
    WrongType,
    MissingField,
    UnknownField,
    OutOfRange,
    Invalid,
};

struct TraversalResult final {
    TraversalCode code = TraversalCode::Invalid;
    /// The offending field, as a path, when there is one.
    std::string field;
    std::string message;
    [[nodiscard]] bool IsValid() const noexcept {
        return code == TraversalCode::Valid;
    }
};

/// Why the rules cannot be used (empty: they can): names and ids, duplicates, a condition without an end or with its end
/// below its start, a rule whose conditions can never hold together, a rule with no condition (it would fit
/// everywhere) or no tag, an `obstacle.`, `gap.` or `env.` number that does not exist, limits.
[[nodiscard]] std::string ValidateTraversalRules(const TraversalRules& rules);

/// Strict: unknown fields, wrong types and everything `ValidateTraversalRules` refuses are errors.
[[nodiscard]] TraversalResult ParseTraversalRules(std::string_view jsonText, TraversalRules& out);
/// The JSON `ParseTraversalRules` reads back (the rules must be valid).
[[nodiscard]] std::string WriteTraversalRulesJson(const TraversalRules& rules);

using TraversalNumberFn = std::function<bool(const std::string& name, double& out)>;

struct TraversalMatch final {
    /// Index of the rule in the set.
    std::size_t rule = 0U;
    std::string id;
    /// How far inside its ranges the situation is: the smallest distance from any number to the nearest limit it has,
    /// in that number's own unit (0 on a limit). A bigger margin is a more comfortable fit.
    double margin = 0.0;
};

struct TraversalMatches final {
    /// Every rule that fits, in the order of the file.
    std::vector<TraversalMatch> matches;
    /// Numbers a rule needed that the caller did not have (those rules did not fit), each once.
    std::vector<std::string> missingNumbers;
};

/// The rules whose conditions all hold. A number that is missing or not finite makes its rule not fit.
[[nodiscard]] TraversalMatches EvaluateTraversalRules(const TraversalRules& rules, const TraversalNumberFn& number);

/// Problems of rules against the tags a pose database offers: a tag no pose can carry, so that no clip can serve it.
/// One line per rule tag that is not in `databaseTags`, naming the rule; and one for a rule none of whose tags is.
[[nodiscard]] std::vector<std::string> CheckTraversalTags(const TraversalRules& rules, std::span<const std::string> databaseTags);

/// Rules that cannot be told apart from an earlier one (same conditions) and so add nothing.
[[nodiscard]] std::vector<std::size_t> FindRepeatedRules(const TraversalRules& rules);

} // namespace AE::PoseDrive
