// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_traversal_document.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace AE::PoseDrive {
namespace {

constexpr std::size_t kMaximumUndoSteps = 200U;

[[nodiscard]] DocumentResult Fail(const DocumentCode code, std::string message) {
    return DocumentResult{code, std::move(message)};
}

/// A rule id not used yet, starting from `stem`.
[[nodiscard]] std::string UniqueRuleId(const TraversalRules& rules, const std::string& stem) {
    const auto used = [&](const std::string& id) {
        return std::ranges::any_of(rules.rules, [&](const TraversalRule& r) { return r.id == id; });
    };
    if (!stem.empty() && !used(stem)) {
        return stem;
    }
    const std::string base = stem.empty() ? "rule" : stem;
    for (std::size_t n = 2U;; ++n) {
        std::string candidate = base + "_" + std::to_string(n);
        if (!used(candidate)) {
            return candidate;
        }
    }
}

[[nodiscard]] std::string Number(const double value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.4g", value);
    return text;
}

[[nodiscard]] std::string Range(const TraversalCondition& condition) {
    if (condition.hasMin && condition.hasMax) {
        return Number(condition.min) + " to " + Number(condition.max);
    }
    return condition.hasMin ? "at least " + Number(condition.min) : "at most " + Number(condition.max);
}

[[nodiscard]] std::string OutOfRange(const std::size_t rule, const std::size_t size, const char* what) {
    return std::string{"there is no "} + what + " " + std::to_string(rule) + " (" + std::to_string(size) + " in all)";
}

} // namespace

bool CreateStarterTraversalRules(const DocumentIo& io, const std::filesystem::path& path) {
    TraversalRules rules;
    rules.id = PathToUtf8(path.stem());
    TraversalCondition height;
    height.name = "obstacle.height";
    height.hasMin = height.hasMax = true;
    height.min = 0.5;
    height.max = 1.0;
    rules.rules.push_back(TraversalRule{"first", {height}, {"traversal"}});
    return io.write && ValidateTraversalRules(rules).empty() && io.write(PathToUtf8(path), kPoseTraversalKind, WriteTraversalRulesJson(rules));
}

TraversalDocument::TraversalDocument(DocumentIo io) : m_io(std::move(io)) {}

DocumentResult TraversalDocument::Open(const std::filesystem::path& path) {
    const std::optional<std::string> payload = m_io.read ? m_io.read(PathToUtf8(path), kPoseTraversalKind) : std::nullopt;
    TraversalRules rules;
    if (!payload.has_value()) {
        return Fail(DocumentCode::CannotRead, PathToUtf8(path.filename()) + " is not a readable traversal rule set.");
    }
    if (const TraversalResult parsed = ParseTraversalRules(*payload, rules); !parsed.IsValid()) {
        return Fail(DocumentCode::CannotRead, PathToUtf8(path.filename()) + ": " + (parsed.field.empty() ? parsed.message : parsed.field + ": " + parsed.message));
    }
    m_open = true;
    m_path = path;
    m_rules = rules;
    m_saved = std::move(rules);
    m_undo.clear();
    m_redo.clear();
    return {};
}

DocumentResult TraversalDocument::Save() {
    if (!m_open) {
        return Fail(DocumentCode::CannotWrite, "There is no traversal rule set open.");
    }
    if (const std::string problem = ValidateTraversalRules(m_rules); !problem.empty()) {
        return Fail(DocumentCode::InvalidSchema, "The rules are not valid, so they are not saved: " + problem);
    }
    if (!m_io.write || !m_io.write(PathToUtf8(m_path), kPoseTraversalKind, WriteTraversalRulesJson(m_rules))) {
        return Fail(DocumentCode::CannotWrite, "Could not write " + PathToUtf8(m_path.filename()) + ".");
    }
    m_saved = m_rules;
    return {};
}

std::string TraversalDocument::Apply(const std::function<std::string(TraversalRules&)>& edit) {
    if (!m_open) {
        return "There is no traversal rule set open.";
    }
    TraversalRules copy = m_rules;
    if (std::string problem = edit(copy); !problem.empty()) {
        return problem;
    }
    if (std::string problem = ValidateTraversalRules(copy); !problem.empty()) {
        return problem;
    }
    if (copy == m_rules) {
        return {};
    }
    m_undo.push_back(std::move(m_rules));
    if (m_undo.size() > kMaximumUndoSteps) {
        m_undo.erase(m_undo.begin());
    }
    m_rules = std::move(copy);
    m_redo.clear();
    return {};
}

bool TraversalDocument::Undo() {
    if (m_undo.empty()) {
        return false;
    }
    m_redo.push_back(std::move(m_rules));
    m_rules = std::move(m_undo.back());
    m_undo.pop_back();
    return true;
}

bool TraversalDocument::Redo() {
    if (m_redo.empty()) {
        return false;
    }
    m_undo.push_back(std::move(m_rules));
    m_rules = std::move(m_redo.back());
    m_redo.pop_back();
    return true;
}

std::string TraversalDocument::SetId(const std::string& id) {
    return Apply([&](TraversalRules& rules) -> std::string {
        rules.id = id;
        return {};
    });
}

std::string TraversalDocument::AddRule(const int after, const std::string& id, const TraversalCondition& condition, const std::string& tag) {
    return Apply([&](TraversalRules& rules) -> std::string {
        if (after < -1 || after >= static_cast<int>(rules.rules.size())) {
            return OutOfRange(static_cast<std::size_t>(std::max(after, 0)), rules.rules.size(), "rule");
        }
        if (std::ranges::any_of(rules.rules, [&](const TraversalRule& r) { return r.id == id; })) {
            return "the rule \"" + id + "\" exists already";
        }
        rules.rules.insert(rules.rules.begin() + (after + 1), TraversalRule{id, {condition}, {tag}});
        return {};
    });
}

std::string TraversalDocument::DuplicateRule(const std::size_t rule) {
    return Apply([&](TraversalRules& rules) -> std::string {
        if (rule >= rules.rules.size()) {
            return OutOfRange(rule, rules.rules.size(), "rule");
        }
        TraversalRule copy = rules.rules[rule];
        copy.id = UniqueRuleId(rules, copy.id);
        rules.rules.insert(rules.rules.begin() + static_cast<std::ptrdiff_t>(rule) + 1, std::move(copy));
        return {};
    });
}

std::string TraversalDocument::RemoveRule(const std::size_t rule) {
    return Apply([&](TraversalRules& rules) -> std::string {
        if (rule >= rules.rules.size()) {
            return OutOfRange(rule, rules.rules.size(), "rule");
        }
        if (rules.rules.size() == 1U) {
            return "a rule set needs at least one rule";
        }
        rules.rules.erase(rules.rules.begin() + static_cast<std::ptrdiff_t>(rule));
        return {};
    });
}

std::string TraversalDocument::MoveRule(const std::size_t from, const std::size_t to) {
    return Apply([&](TraversalRules& rules) -> std::string {
        if (from >= rules.rules.size() || to >= rules.rules.size()) {
            return OutOfRange(std::max(from, to), rules.rules.size(), "rule");
        }
        TraversalRule moved = std::move(rules.rules[from]);
        rules.rules.erase(rules.rules.begin() + static_cast<std::ptrdiff_t>(from));
        rules.rules.insert(rules.rules.begin() + static_cast<std::ptrdiff_t>(to), std::move(moved));
        return {};
    });
}

std::string TraversalDocument::RenameRule(const std::size_t rule, const std::string& id) {
    return Apply([&](TraversalRules& rules) -> std::string {
        if (rule >= rules.rules.size()) {
            return OutOfRange(rule, rules.rules.size(), "rule");
        }
        for (std::size_t other = 0U; other < rules.rules.size(); ++other) {
            if (other != rule && rules.rules[other].id == id) {
                return "the rule \"" + id + "\" exists already";
            }
        }
        rules.rules[rule].id = id;
        return {};
    });
}

std::string TraversalDocument::AddCondition(const std::size_t rule, const TraversalCondition& condition) {
    return Apply([&](TraversalRules& rules) -> std::string {
        if (rule >= rules.rules.size()) {
            return OutOfRange(rule, rules.rules.size(), "rule");
        }
        rules.rules[rule].conditions.push_back(condition);
        return {};
    });
}

std::string TraversalDocument::SetCondition(const std::size_t rule, const std::size_t condition, const TraversalCondition& value) {
    return Apply([&](TraversalRules& rules) -> std::string {
        if (rule >= rules.rules.size()) {
            return OutOfRange(rule, rules.rules.size(), "rule");
        }
        if (condition >= rules.rules[rule].conditions.size()) {
            return OutOfRange(condition, rules.rules[rule].conditions.size(), "condition");
        }
        rules.rules[rule].conditions[condition] = value;
        return {};
    });
}

std::string TraversalDocument::RemoveCondition(const std::size_t rule, const std::size_t condition) {
    return Apply([&](TraversalRules& rules) -> std::string {
        if (rule >= rules.rules.size()) {
            return OutOfRange(rule, rules.rules.size(), "rule");
        }
        auto& conditions = rules.rules[rule].conditions;
        if (condition >= conditions.size()) {
            return OutOfRange(condition, conditions.size(), "condition");
        }
        if (conditions.size() == 1U) {
            return "a rule with no condition would fit everywhere; remove the rule instead";
        }
        conditions.erase(conditions.begin() + static_cast<std::ptrdiff_t>(condition));
        return {};
    });
}

std::string TraversalDocument::AddTag(const std::size_t rule, const std::string& tag) {
    return Apply([&](TraversalRules& rules) -> std::string {
        if (rule >= rules.rules.size()) {
            return OutOfRange(rule, rules.rules.size(), "rule");
        }
        rules.rules[rule].tags.push_back(tag);
        return {};
    });
}

std::string TraversalDocument::RemoveTag(const std::size_t rule, const std::string& tag) {
    return Apply([&](TraversalRules& rules) -> std::string {
        if (rule >= rules.rules.size()) {
            return OutOfRange(rule, rules.rules.size(), "rule");
        }
        auto& tags = rules.rules[rule].tags;
        const auto found = std::find(tags.begin(), tags.end(), tag);
        if (found == tags.end()) {
            return "the rule \"" + rules.rules[rule].id + "\" has no tag \"" + tag + "\"";
        }
        if (tags.size() == 1U) {
            return "a rule needs at least one tag: the poses that serve it";
        }
        tags.erase(found);
        return {};
    });
}

std::string TraversalDocument::RenameTag(const std::string& from, const std::string& to) {
    return Apply([&](TraversalRules& rules) -> std::string {
        bool any = false;
        for (TraversalRule& rule : rules.rules) {
            for (std::string& tag : rule.tags) {
                if (tag == from) {
                    tag = to;
                    any = true;
                }
            }
        }
        return any ? std::string{} : "no rule has the tag \"" + from + "\"";
    });
}

std::vector<TraversalProblem> TraversalDocument::Problems(const LibraryEntry* entry) const {
    std::vector<TraversalProblem> problems;
    if (!m_open) {
        return problems;
    }
    if (const std::string invalid = ValidateTraversalRules(m_rules); !invalid.empty()) {
        problems.push_back(TraversalProblem{TraversalProblem::Kind::Invalid, -1, invalid});
        return problems;   // the rest only makes sense for rules that can be used
    }
    for (const std::size_t repeated : FindRepeatedRules(m_rules)) {
        problems.push_back(TraversalProblem{TraversalProblem::Kind::Repeated, static_cast<int>(repeated),
                                            "rule \"" + m_rules.rules[repeated].id + "\" has the same conditions as an earlier rule, so it adds nothing"});
    }
    if (entry == nullptr || entry->database == nullptr) {
        return problems;
    }
    const std::vector<std::string>& tags = entry->database->Schema().tags;
    for (std::string& line : CheckTraversalTags(m_rules, tags)) {
        problems.push_back(TraversalProblem{TraversalProblem::Kind::TagMissing, -1, std::move(line)});
    }
    const TraversalCoverage coverage = CoverTraversal(m_rules, *entry);
    for (const std::size_t rule : coverage.unserved) {
        problems.push_back(TraversalProblem{TraversalProblem::Kind::Unserved, static_cast<int>(rule),
                                            "rule \"" + m_rules.rules[rule].id + "\": no clip of the database can serve it"});
    }
    for (const std::string& line : coverage.problems) {
        const bool alreadySaid = std::ranges::any_of(problems, [&](const TraversalProblem& p) { return p.text == line; });
        const bool conflicting = line.find("requires") != std::string::npos || line.find("contradict") != std::string::npos;
        if (!alreadySaid && conflicting) {
            problems.push_back(TraversalProblem{TraversalProblem::Kind::Conflicting, -1, line});
        }
    }
    return problems;
}

TraversalTestResult TraversalDocument::Test(const TraversalNumberFn& numbers) const {
    TraversalTestResult result;
    if (!m_open) {
        return result;
    }
    for (std::size_t r = 0U; r < m_rules.rules.size(); ++r) {
        const TraversalRule& rule = m_rules.rules[r];
        TraversalTestRow row;
        row.rule = r;
        row.fits = true;
        for (const TraversalCondition& condition : rule.conditions) {
            double value = 0.0;
            if (!numbers || !numbers(condition.name, value)) {
                row.fits = false;
                row.reason = "no value for " + condition.name;
                break;
            }
            if (!std::isfinite(value) || (condition.hasMin && value < condition.min) || (condition.hasMax && value > condition.max)) {
                row.fits = false;
                row.reason = condition.name + " is " + Number(value) + ", needs " + Range(condition);
                break;
            }
        }
        result.rows.push_back(std::move(row));
    }
    TraversalMatches matches = EvaluateTraversalRules(m_rules, numbers);
    std::stable_sort(matches.matches.begin(), matches.matches.end(),
                     [](const TraversalMatch& a, const TraversalMatch& b) { return a.margin > b.margin; });
    for (const TraversalMatch& match : matches.matches) {
        result.rows[match.rule].margin = match.margin;
    }
    result.ranked = std::move(matches.matches);
    return result;
}

} // namespace AE::PoseDrive
