// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include "posedrive_document.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace AE::PoseDrive {

[[nodiscard]] inline std::string FilterLower(std::string text) {
    std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}
[[nodiscard]] inline std::string FilterFloat(float value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%g", static_cast<double>(value));
    return buffer;
}
[[nodiscard]] inline bool FilterParseFloat(std::string_view text, float& out) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) text.remove_prefix(1U);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) text.remove_suffix(1U);
    if (text.empty()) return false;
    const std::string trimmed(text);
    char* end = nullptr;
    const float value = std::strtof(trimmed.c_str(), &end);
    if (end != trimmed.c_str() + trimmed.size() || !std::isfinite(value)) return false;
    out = value;
    return true;
}

[[nodiscard]] inline bool MatchesClipFilter(const DocumentClip& clip, const std::string& query) {
    if (std::ranges::all_of(query, [](unsigned char c) { return std::isspace(c) != 0; })) return true;

    std::string searchable = FilterLower(clip.name);
    const auto append = [&searchable](const std::vector<std::string>& values) {
        for (const std::string& value : values) searchable += " " + FilterLower(value);
    };
    append(clip.tags);
    append(clip.requirements);
    if (clip.missing) searchable += " missing";
    if (clip.metadataValid) {
        if (clip.hasBones) searchable += " skeletal bones";
        if (clip.hasRest) searchable += " rest skeleton";
        if (clip.conformed) searchable += " conformed retargeted";
        if (clip.objectSampleCount > 0U || clip.objectTrackCount > 0U) searchable += " object transform";
        if (clip.morphTrackCount > 0U) searchable += " facial morph blendshape";
        if (clip.eventCount > 0U) searchable += " events markers";
        searchable += " " + FilterFloat(static_cast<float>(clip.durationSeconds));
        searchable += " " + std::to_string(clip.boneTrackCount) + " bones";
        searchable += " " + std::to_string(clip.restBoneCount) + " restbones";
    }

    const auto hasTag = [&clip](const std::string& value) {
        return std::ranges::any_of(clip.tags, [&](const std::string& tag) {
            return FilterLower(tag).find(value) != std::string::npos;
        });
    };
    const auto numericMatch = [](const std::string& token, const std::string& key, const double actual) {
        if (!token.starts_with(key)) return std::optional<bool>{};
        const std::string expression = token.substr(key.size());
        std::size_t opSize = 0U;
        enum class Op { Equal, Greater, GreaterEqual, Less, LessEqual } op = Op::Equal;
        if (expression.starts_with(">=")) { op = Op::GreaterEqual; opSize = 2U; }
        else if (expression.starts_with("<=")) { op = Op::LessEqual; opSize = 2U; }
        else if (expression.starts_with(">")) { op = Op::Greater; opSize = 1U; }
        else if (expression.starts_with("<")) { op = Op::Less; opSize = 1U; }
        else if (expression.starts_with("=")) { op = Op::Equal; opSize = 1U; }
        else return std::optional<bool>{};
        float expected = 0.0F;
        if (!FilterParseFloat(std::string_view(expression).substr(opSize), expected)) return std::optional<bool>{false};
        switch (op) {
        case Op::Equal: return std::optional<bool>{std::abs(actual - expected) <= 0.0001};
        case Op::Greater: return std::optional<bool>{actual > expected};
        case Op::GreaterEqual: return std::optional<bool>{actual >= expected};
        case Op::Less: return std::optional<bool>{actual < expected};
        case Op::LessEqual: return std::optional<bool>{actual <= expected};
        }
        return std::optional<bool>{false};
    };

    // All terms are ANDed. Field terms provide precise filters; plain terms search names,
    // tags, requirements and the metadata that is actually available from the host.
    const std::string normalized = FilterLower(query);
    std::size_t start = 0U;
    while (start < normalized.size()) {
        while (start < normalized.size() && std::isspace(static_cast<unsigned char>(normalized[start])) != 0) ++start;
        if (start == normalized.size()) break;
        std::size_t finish = start;
        while (finish < normalized.size() && std::isspace(static_cast<unsigned char>(normalized[finish])) == 0) ++finish;
        const std::string token = normalized.substr(start, finish - start);
        bool matched = false;

        if (token.starts_with("tag:")) {
            const std::string value = token.substr(4U);
            matched = !value.empty() && hasTag(value);
        } else if (token.starts_with("needs:") || token.starts_with("req:")) {
            const std::size_t prefix = token.starts_with("needs:") ? 6U : 4U;
            const std::string value = token.substr(prefix);
            matched = !value.empty() && std::ranges::any_of(clip.requirements, [&](const std::string& requirement) {
                return FilterLower(requirement).find(value) != std::string::npos;
            });
        } else if (token == "status:missing" || token == "missing:true") {
            matched = clip.missing;
        } else if (token == "status:ready" || token == "missing:false") {
            matched = !clip.missing && clip.metadataValid;
        } else if (token == "status:unknown") {
            matched = !clip.missing && !clip.metadataValid;
        } else if (token == "type:skeletal" || token == "type:bone") {
            matched = clip.metadataValid && clip.hasBones;
        } else if (token == "type:object") {
            matched = clip.metadataValid && (clip.objectSampleCount > 0U || clip.objectTrackCount > 0U);
        } else if (token == "type:facial" || token == "type:morph") {
            matched = clip.metadataValid && clip.morphTrackCount > 0U;
        } else if (token == "conformed:true") {
            matched = clip.metadataValid && clip.conformed;
        } else if (token == "conformed:false") {
            matched = clip.metadataValid && !clip.conformed;
        } else if (const auto value = numericMatch(token, "duration", clip.durationSeconds); value.has_value()) {
            matched = clip.metadataValid && *value;
        } else if (const auto value = numericMatch(token, "events", static_cast<double>(clip.eventCount)); value.has_value()) {
            matched = clip.metadataValid && *value;
        } else if (const auto value = numericMatch(token, "bones", static_cast<double>(clip.restBoneCount)); value.has_value()) {
            matched = clip.metadataValid && *value;
        } else {
            matched = searchable.find(token) != std::string::npos;
        }

        if (!matched) return false;
        start = finish;
    }
    return true;
}


// A metadata predicate needs the bank's inspected summaries. Ordinary names,
// tags and requirements must filter immediately from the existing document.
// This is conservative: a plain word can also be a substring of any emitted
// metadata word or numeric value, so such tokens still need inspection.
[[nodiscard]] inline bool ClipFilterNeedsMetadata(const std::string& query) {
    const auto normalized = FilterLower(query);
    constexpr std::array<std::string_view, 11> predicates{
        "status:missing", "missing:true", "status:ready", "missing:false", "status:unknown",
        "type:skeletal", "type:bone", "type:object", "type:facial", "type:morph", "conformed:true"
    };
    constexpr std::array<std::string_view, 15> words{
        "missing", "skeletal", "bones", "rest", "skeleton", "conformed", "retargeted", "object",
        "transform", "facial", "morph", "blendshape", "events", "markers", "restbones"
    };
    // The %g formatter in MatchesClipFilter may emit decimal/scientific
    // notation, including the active C locale's decimal separator.
    std::string numericCharacters = "0123456789e+-.";
    if (const auto* locale = std::localeconv(); locale && locale->decimal_point) {
        numericCharacters += locale->decimal_point;
    }
    std::size_t start = 0U;
    while (start < normalized.size()) {
        while (start < normalized.size() && std::isspace(static_cast<unsigned char>(normalized[start])) != 0) ++start;
        if (start == normalized.size()) break;
        std::size_t finish = start;
        while (finish < normalized.size() && std::isspace(static_cast<unsigned char>(normalized[finish])) == 0) ++finish;
        const std::string_view token(normalized.data() + start, finish - start);
        start = finish;
        if (token.starts_with("tag:") || token.starts_with("needs:") || token.starts_with("req:")) continue;
        if (token == "conformed:false" || std::ranges::find(predicates, token) != predicates.end()) return true;
        for (const auto key : {std::string_view("duration"), std::string_view("events"), std::string_view("bones")}) {
            if (token.starts_with(key) && token.size() > key.size() &&
                (token[key.size()] == '=' || token[key.size()] == '<' || token[key.size()] == '>')) return true;
        }
        if (std::ranges::any_of(words, [token](std::string_view word) { return word.find(token) != std::string_view::npos; })) return true;
        if (token.find_first_not_of(numericCharacters) == std::string_view::npos ||
            std::string_view("-infinity").find(token) != std::string_view::npos ||
            std::string_view("-nan(ind)").find(token) != std::string_view::npos ||
            std::string_view("1.#inf").find(token) != std::string_view::npos ||
            std::string_view("1.#qnan").find(token) != std::string_view::npos ||
            std::string_view("1.#snan").find(token) != std::string_view::npos) return true;
    }
    return false;
}

} // namespace AE::PoseDrive
