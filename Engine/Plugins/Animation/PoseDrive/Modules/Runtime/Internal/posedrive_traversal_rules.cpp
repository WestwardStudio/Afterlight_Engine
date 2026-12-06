// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_traversal_rules.h"

#include "posedrive_environment.h"
#include "posedrive_json.h"
#include "posedrive_obstacle_shape.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace AE::PoseDrive {

namespace {

constexpr std::size_t kMaximumNameBytes = 64U;
constexpr double kLimit = 1.0e9;

[[nodiscard]] bool IsName(const std::string_view value) noexcept {
    if (value.empty() || value.size() > kMaximumNameBytes) {
        return false;
    }
    return std::all_of(value.begin(), value.end(), [](const char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
    });
}

[[nodiscard]] bool StartsWith(const std::string_view text, const std::string_view prefix) noexcept {
    return text.size() >= prefix.size() && text.substr(0U, prefix.size()) == prefix;
}

[[nodiscard]] TraversalResult Fail(const TraversalCode code, std::string field, std::string message) {
    return TraversalResult{code, std::move(field), std::move(message)};
}

[[nodiscard]] TraversalResult FromJson(const Json::Status& status) {
    if (!status) {
        return TraversalResult{TraversalCode::Valid, {}, {}};
    }
    switch (status->kind) {
    case Json::ErrorKind::Missing:
        return Fail(TraversalCode::MissingField, status->field, status->message);
    case Json::ErrorKind::OutOfRange:
        return Fail(TraversalCode::OutOfRange, status->field, status->message);
    case Json::ErrorKind::Unknown:
        return Fail(TraversalCode::UnknownField, status->field, status->message);
    case Json::ErrorKind::WrongType:
        break;
    }
    return Fail(TraversalCode::WrongType, status->field, status->message);
}

/// Whether `value` is inside the condition; `margin` gets the distance to the nearest limit the condition has.
[[nodiscard]] bool Holds(const TraversalCondition& condition, const double value, double& margin) noexcept {
    if (!std::isfinite(value) || (condition.hasMin && value < condition.min) || (condition.hasMax && value > condition.max)) {
        return false;
    }
    margin = std::numeric_limits<double>::infinity();
    if (condition.hasMin) {
        margin = std::min(margin, value - condition.min);
    }
    if (condition.hasMax) {
        margin = std::min(margin, condition.max - value);
    }
    return true;
}

} // namespace

std::string ValidateTraversalRules(const TraversalRules& set) {
    if (!IsName(set.id)) {
        return "the rule set needs an id of 1 to 64 letters, digits, '_', '-' or '.'";
    }
    if (set.rules.empty() || set.rules.size() > kMaximumTraversalRules) {
        return "the rule set needs 1 to " + std::to_string(kMaximumTraversalRules) + " rules";
    }
    for (std::size_t r = 0U; r < set.rules.size(); ++r) {
        const TraversalRule& rule = set.rules[r];
        const std::string where = "rule " + std::to_string(r) + (rule.id.empty() ? std::string{} : " \"" + rule.id + "\"");
        if (!IsName(rule.id)) {
            return where + ": the id needs 1 to 64 letters, digits, '_', '-' or '.'";
        }
        for (std::size_t other = 0U; other < r; ++other) {
            if (set.rules[other].id == rule.id) {
                return where + ": the id is used twice";
            }
        }
        if (rule.conditions.empty()) {
            return where + ": a rule with no condition would fit everywhere";
        }
        if (rule.conditions.size() > kMaximumRuleConditions) {
            return where + ": at most " + std::to_string(kMaximumRuleConditions) + " conditions";
        }
        if (rule.tags.empty() || rule.tags.size() > kMaximumRuleTags) {
            return where + ": it needs 1 to " + std::to_string(kMaximumRuleTags) + " tags (the poses that serve it)";
        }
        for (std::size_t t = 0U; t < rule.tags.size(); ++t) {
            if (!IsName(rule.tags[t])) {
                return where + ": a tag needs 1 to 64 letters, digits, '_', '-' or '.'";
            }
            if (std::find(rule.tags.begin(), rule.tags.begin() + static_cast<std::ptrdiff_t>(t), rule.tags[t]) !=
                rule.tags.begin() + static_cast<std::ptrdiff_t>(t)) {
                return where + ": the tag \"" + rule.tags[t] + "\" is listed twice";
            }
        }
        // Per name: the range all its conditions leave. It must not be empty.
        std::map<std::string, std::pair<double, double>> allowed;
        for (std::size_t c = 0U; c < rule.conditions.size(); ++c) {
            const TraversalCondition& condition = rule.conditions[c];
            const std::string at = where + ", condition " + std::to_string(c);
            if (!IsName(condition.name)) {
                return at + ": the name needs 1 to 64 letters, digits, '_', '-' or '.'";
            }
            if ((StartsWith(condition.name, "obstacle.") || StartsWith(condition.name, "gap.")) && !IsShapeName(condition.name)) {
                return at + ": \"" + condition.name + "\" is not a shape number";
            }
            if (StartsWith(condition.name, "env.") && !IsEnvironmentName(condition.name)) {
                return at + ": \"" + condition.name + "\" is not an environment number";
            }
            if (!condition.hasMin && !condition.hasMax) {
                return at + ": give a min, a max or both";
            }
            if ((condition.hasMin && !std::isfinite(condition.min)) || (condition.hasMax && !std::isfinite(condition.max)) ||
                std::fabs(condition.min) > kLimit || std::fabs(condition.max) > kLimit) {
                return at + ": the limits must be finite numbers";
            }
            if (condition.hasMin && condition.hasMax && condition.min > condition.max) {
                return at + ": min is above max";
            }
            auto found = allowed.try_emplace(condition.name, -std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity()).first;
            if (condition.hasMin) {
                found->second.first = std::max(found->second.first, condition.min);
            }
            if (condition.hasMax) {
                found->second.second = std::min(found->second.second, condition.max);
            }
            if (found->second.first > found->second.second) {
                return where + ": its conditions on \"" + condition.name + "\" leave no value, so it can never fit";
            }
        }
    }
    return {};
}

TraversalResult ParseTraversalRules(const std::string_view jsonText, TraversalRules& out) {
    if (jsonText.size() > kMaximumTraversalFileBytes) {
        return Fail(TraversalCode::FileTooLarge, {}, "The traversal rules are larger than " + std::to_string(kMaximumTraversalFileBytes) + " bytes.");
    }
    const Json::Value root = Json::Value::parse(jsonText.begin(), jsonText.end(), nullptr, /*allow_exceptions=*/false);
    if (root.is_discarded()) {
        return Fail(TraversalCode::ParseError, {}, "The traversal rules are not valid JSON.");
    }
    if (!root.is_object()) {
        return Fail(TraversalCode::WrongType, {}, "Expected a JSON object at the top level.");
    }
    TraversalResult result = FromJson(Json::RejectUnknownFields(root, {}, {"schemaVersion", "id", "rules"}));
    if (!result.IsValid()) {
        return result;
    }
    TraversalRules set;
    std::uint32_t version = 0U;
    result = FromJson(Json::ReadUnsigned32(root, {}, "schemaVersion", true, version));
    if (!result.IsValid()) {
        return result;
    }
    if (version != kTraversalSchemaVersion) {
        return Fail(TraversalCode::OutOfRange, "schemaVersion", "Only traversal schema version 1 is supported.");
    }
    result = FromJson(Json::ReadString(root, {}, "id", true, set.id));
    const Json::Value* list = nullptr;
    if (result.IsValid()) {
        result = FromJson(Json::ReadArray(root, {}, "rules", true, list));
    }
    if (!result.IsValid()) {
        return result;
    }
    if (list->size() > kMaximumTraversalRules) {
        return Fail(TraversalCode::OutOfRange, "rules", "At most " + std::to_string(kMaximumTraversalRules) + " rules.");
    }
    for (std::size_t r = 0U; r < list->size(); ++r) {
        const Json::Value& json = (*list)[r];
        const std::string path = "rules[" + std::to_string(r) + "]";
        if (!json.is_object()) {
            return Fail(TraversalCode::WrongType, path, "Expected an object.");
        }
        result = FromJson(Json::RejectUnknownFields(json, path, {"id", "conditions", "tags"}));
        TraversalRule rule;
        if (result.IsValid()) {
            result = FromJson(Json::ReadString(json, path, "id", true, rule.id));
        }
        const Json::Value* conditions = nullptr;
        const Json::Value* tags = nullptr;
        if (result.IsValid()) {
            result = FromJson(Json::ReadArray(json, path, "conditions", true, conditions));
        }
        if (result.IsValid()) {
            result = FromJson(Json::ReadArray(json, path, "tags", true, tags));
        }
        if (!result.IsValid()) {
            return result;
        }
        if (conditions->size() > kMaximumRuleConditions || tags->size() > kMaximumRuleTags) {
            return Fail(TraversalCode::OutOfRange, path, "Too many conditions or tags.");
        }
        for (std::size_t c = 0U; c < conditions->size(); ++c) {
            const Json::Value& item = (*conditions)[c];
            const std::string at = Json::Join(path, "conditions") + "[" + std::to_string(c) + "]";
            if (!item.is_object()) {
                return Fail(TraversalCode::WrongType, at, "Expected an object.");
            }
            result = FromJson(Json::RejectUnknownFields(item, at, {"name", "min", "max"}));
            TraversalCondition condition;
            if (result.IsValid()) {
                result = FromJson(Json::ReadString(item, at, "name", true, condition.name));
            }
            if (result.IsValid()) {
                result = FromJson(Json::ReadNumber(item, at, "min", false, -kLimit, true, kLimit, condition.min));
                condition.hasMin = item.contains("min");
            }
            if (result.IsValid()) {
                result = FromJson(Json::ReadNumber(item, at, "max", false, -kLimit, true, kLimit, condition.max));
                condition.hasMax = item.contains("max");
            }
            if (!result.IsValid()) {
                return result;
            }
            rule.conditions.push_back(std::move(condition));
        }
        for (const Json::Value& tag : *tags) {
            if (!tag.is_string()) {
                return Fail(TraversalCode::WrongType, Json::Join(path, "tags"), "Expected an array of strings.");
            }
            rule.tags.push_back(tag.get<std::string>());
        }
        set.rules.push_back(std::move(rule));
    }
    if (std::string problem = ValidateTraversalRules(set); !problem.empty()) {
        return Fail(TraversalCode::Invalid, {}, std::move(problem));
    }
    out = std::move(set);
    return TraversalResult{TraversalCode::Valid, {}, {}};
}

std::string WriteTraversalRulesJson(const TraversalRules& set) {
    Json::Value root = Json::Value::object();
    root["schemaVersion"] = kTraversalSchemaVersion;
    root["id"] = set.id;
    Json::Value rules = Json::Value::array();
    for (const TraversalRule& rule : set.rules) {
        Json::Value json = Json::Value::object();
        json["id"] = rule.id;
        Json::Value conditions = Json::Value::array();
        for (const TraversalCondition& condition : rule.conditions) {
            Json::Value item = Json::Value::object();
            item["name"] = condition.name;
            if (condition.hasMin) {
                item["min"] = condition.min;
            }
            if (condition.hasMax) {
                item["max"] = condition.max;
            }
            conditions.push_back(std::move(item));
        }
        json["conditions"] = std::move(conditions);
        json["tags"] = rule.tags;
        rules.push_back(std::move(json));
    }
    root["rules"] = std::move(rules);
    return root.dump(2);
}

TraversalMatches EvaluateTraversalRules(const TraversalRules& set, const TraversalNumberFn& number) {
    TraversalMatches out;
    for (std::size_t r = 0U; r < set.rules.size(); ++r) {
        const TraversalRule& rule = set.rules[r];
        bool fits = true;
        double margin = std::numeric_limits<double>::infinity();
        for (const TraversalCondition& condition : rule.conditions) {
            double value = 0.0;
            if (!number || !number(condition.name, value)) {
                if (std::find(out.missingNumbers.begin(), out.missingNumbers.end(), condition.name) == out.missingNumbers.end()) {
                    out.missingNumbers.push_back(condition.name);
                }
                fits = false;
                continue;
            }
            double conditionMargin = 0.0;
            if (!Holds(condition, value, conditionMargin)) {
                fits = false;
                continue;
            }
            margin = std::min(margin, conditionMargin);
        }
        if (fits) {
            out.matches.push_back(TraversalMatch{r, rule.id, margin});
        }
    }
    return out;
}

std::vector<std::string> CheckTraversalTags(const TraversalRules& set, const std::span<const std::string> databaseTags) {
    std::vector<std::string> problems;
    const auto offered = [&](const std::string& tag) { return std::find(databaseTags.begin(), databaseTags.end(), tag) != databaseTags.end(); };
    for (const TraversalRule& rule : set.rules) {
        std::size_t served = 0U;
        for (const std::string& tag : rule.tags) {
            if (offered(tag)) {
                ++served;
            } else {
                problems.push_back("rule \"" + rule.id + "\": the database has no tag \"" + tag + "\"");
            }
        }
        if (served == 0U) {
            problems.push_back("rule \"" + rule.id + "\": none of its tags is in the database, so no clip can serve it");
        }
    }
    return problems;
}

std::vector<std::size_t> FindRepeatedRules(const TraversalRules& set) {
    const auto sameConditions = [](const TraversalRule& a, const TraversalRule& b) {
        if (a.conditions.size() != b.conditions.size()) {
            return false;
        }
        return std::all_of(a.conditions.begin(), a.conditions.end(), [&](const TraversalCondition& c) {
            return std::find(b.conditions.begin(), b.conditions.end(), c) != b.conditions.end();
        });
    };
    std::vector<std::size_t> repeated;
    for (std::size_t r = 1U; r < set.rules.size(); ++r) {
        for (std::size_t earlier = 0U; earlier < r; ++earlier) {
            if (sameConditions(set.rules[earlier], set.rules[r])) {
                repeated.push_back(r);
                break;
            }
        }
    }
    return repeated;
}

} // namespace AE::PoseDrive
