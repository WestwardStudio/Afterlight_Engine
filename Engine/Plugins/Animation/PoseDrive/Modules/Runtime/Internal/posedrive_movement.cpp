// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_movement.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

namespace AE::PoseDrive {

namespace {

constexpr float kMaximumSpeed = 100.0F;

[[nodiscard]] std::string_view Trim(std::string_view text) noexcept {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1U);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1U);
    }
    return text;
}

[[nodiscard]] bool ParseNumber(std::string_view text, float& out) {
    const std::string copy(Trim(text));
    if (copy.empty()) {
        return false;
    }
    char* end = nullptr;
    errno = 0;
    const float value = std::strtof(copy.c_str(), &end);
    if (errno != 0 || end != copy.c_str() + copy.size() || !std::isfinite(value)) {
        return false;
    }
    out = value;
    return true;
}

[[nodiscard]] bool ParseRange(std::string_view text, float& low, float& high) {
    const std::size_t dots = text.find("..");
    if (dots == std::string_view::npos) {
        return false;
    }
    return ParseNumber(text.substr(0U, dots), low) && ParseNumber(text.substr(dots + 2U), high);
}

[[nodiscard]] bool InDirection(const MovementCategory& category, const float degrees, const float margin) noexcept {
    if (!category.hasDirection) {
        return true;
    }
    const float low = category.directionMin - margin;
    const float high = category.directionMax + margin;
    if (category.directionMin <= category.directionMax) {
        // A margin can carry the range across 180; compare on the circle.
        const float width = category.directionMax - category.directionMin + 2.0F * margin;
        if (width >= 360.0F) {
            return true;
        }
        const float center = 0.5F * (low + high);
        float delta = std::fmod(degrees - center + 540.0F, 360.0F) - 180.0F;
        return std::fabs(delta) <= 0.5F * width;
    }
    const float width = (360.0F - (category.directionMin - category.directionMax)) + 2.0F * margin;
    if (width >= 360.0F) {
        return true;
    }
    const float center = category.directionMin + 0.5F * (360.0F - (category.directionMin - category.directionMax));
    const float delta = std::fmod(degrees - center + 540.0F, 360.0F) - 180.0F;
    return std::fabs(delta) <= 0.5F * width;
}

[[nodiscard]] float DirectionSpan(const MovementCategory& category) noexcept {
    if (!category.hasDirection) {
        return 360.0F;
    }
    return category.directionMin <= category.directionMax ? category.directionMax - category.directionMin
                                                         : 360.0F - (category.directionMin - category.directionMax);
}

} // namespace

MovementParseResult ParseMovementCategory(const std::string_view id, const std::string_view text) {
    MovementParseResult result;
    MovementCategory& category = result.category;
    category.id = std::string(id);
    if (id.empty()) {
        result.problem = "a movement category needs an id";
        return result;
    }
    bool haveTags = false;
    std::size_t start = 0U;
    while (start <= text.size()) {
        std::size_t end = text.find(';', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        const std::string_view part = Trim(text.substr(start, end - start));
        start = end + 1U;
        if (part.empty()) {
            continue;
        }
        const std::size_t equals = part.find('=');
        if (equals == std::string_view::npos) {
            result.problem = "category \"" + std::string(id) + "\": \"" + std::string(part) + "\" is not key=value";
            return result;
        }
        const std::string_view key = Trim(part.substr(0U, equals));
        const std::string_view value = Trim(part.substr(equals + 1U));
        if (key == "speed") {
            if (category.hasSpeed || !ParseRange(value, category.speedMin, category.speedMax) || category.speedMin < 0.0F ||
                category.speedMin > category.speedMax || category.speedMax > kMaximumSpeed) {
                result.problem = "category \"" + std::string(id) + "\": speed must be once, as min..max, 0 <= min <= max <= 100";
                return result;
            }
            category.hasSpeed = true;
        } else if (key == "direction") {
            if (category.hasDirection || !ParseRange(value, category.directionMin, category.directionMax) ||
                category.directionMin < -180.0F || category.directionMin > 180.0F || category.directionMax < -180.0F ||
                category.directionMax > 180.0F) {
                result.problem = "category \"" + std::string(id) + "\": direction must be once, as min..max inside -180..180";
                return result;
            }
            category.hasDirection = true;
        } else if (key.rfind("param.", 0U) == 0U) {
            MovementCondition condition;
            condition.parameter = std::string(key.substr(6U));
            float low = 0.0F;
            float high = 0.0F;
            const bool range = ParseRange(value, low, high);
            if (!range && ParseNumber(value, low)) {
                high = low;
            } else if (!range) {
                low = 1.0F;
                high = 0.0F;
            }
            const bool duplicate = std::any_of(category.conditions.begin(), category.conditions.end(),
                                               [&](const MovementCondition& c) { return c.parameter == condition.parameter; });
            if (condition.parameter.empty() || low > high || duplicate) {
                result.problem = "category \"" + std::string(id) + "\": \"" + std::string(key) + "\" must be once, a number or min..max";
                return result;
            }
            condition.min = low;
            condition.max = high;
            category.conditions.push_back(std::move(condition));
        } else if (key == "tags") {
            if (haveTags) {
                result.problem = "category \"" + std::string(id) + "\": tags given twice";
                return result;
            }
            haveTags = true;
            std::size_t from = 0U;
            while (from <= value.size()) {
                std::size_t comma = value.find(',', from);
                if (comma == std::string_view::npos) {
                    comma = value.size();
                }
                const std::string_view name = Trim(value.substr(from, comma - from));
                from = comma + 1U;
                if (!name.empty()) {
                    category.tags.emplace_back(name);
                }
            }
        } else {
            result.problem = "category \"" + std::string(id) + "\": there is no key \"" + std::string(key) + "\"";
            return result;
        }
    }
    if (!category.hasSpeed && !category.hasDirection && category.conditions.empty()) {
        result.problem = "category \"" + std::string(id) + "\" needs a speed, a direction or a param to tell when it applies";
    }
    return result;
}

MovementConditionResult ParseRequirement(const std::string_view text) {
    MovementConditionResult result;
    const std::size_t equals = text.find('=');
    if (equals == std::string_view::npos) {
        result.problem = "the requirement \"" + std::string(text) + "\" is not name=range";
        return result;
    }
    const std::string_view name = Trim(text.substr(0U, equals));
    const std::string_view value = Trim(text.substr(equals + 1U));
    float low = 0.0F;
    float high = 0.0F;
    const bool range = ParseRange(value, low, high);
    if (!range && ParseNumber(value, low)) {
        high = low;
    } else if (!range) {
        result.problem = "the requirement \"" + std::string(text) + "\" needs a number or min..max";
        return result;
    }
    if (name.empty() || name.size() > 128U || low > high) {
        result.problem = "the requirement \"" + std::string(text) + "\" needs a name and min <= max";
        return result;
    }
    result.condition = MovementCondition{std::string(name), low, high};
    return result;
}

bool MovementContains(const MovementCategory& category, const MovementState& state, const MovementMargins& margins) {
    if ((category.hasSpeed || category.hasDirection) && !state.hasVelocity) {
        return false;
    }
    if (category.hasSpeed && (state.speed < category.speedMin - margins.speed || state.speed > category.speedMax + margins.speed)) {
        return false;
    }
    if (!InDirection(category, state.directionDegrees, margins.direction)) {
        return false;
    }
    for (const MovementCondition& condition : category.conditions) {
        double value = 0.0;
        if (!state.number || !state.number(condition.parameter, value) || !std::isfinite(value) ||
            value < condition.min - static_cast<double>(margins.parameter) ||
            value > condition.max + static_cast<double>(margins.parameter)) {
            return false;
        }
    }
    return true;
}

bool MovementSelector::UsesVelocity() const noexcept {
    return std::any_of(m_categories.begin(), m_categories.end(),
                       [](const MovementCategory& c) { return c.hasSpeed || c.hasDirection; });
}

bool MovementSelector::Add(MovementCategory category, std::string& problem) {
    const bool duplicate = std::any_of(m_categories.begin(), m_categories.end(),
                                       [&](const MovementCategory& c) { return c.id == category.id; });
    if (duplicate) {
        problem = "the category \"" + category.id + "\" is declared twice";
        return false;
    }
    m_categories.push_back(std::move(category));
    return true;
}

int MovementSelector::Select(const MovementState& state, const int current, const MovementMargins& margins) const {
    if (state.hasVelocity && (!std::isfinite(state.speed) || !std::isfinite(state.directionDegrees))) {
        return -1;
    }
    if (current >= 0 && static_cast<std::size_t>(current) < m_categories.size() &&
        MovementContains(m_categories[static_cast<std::size_t>(current)], state, margins)) {
        return current;
    }
    int best = -1;
    std::size_t bestConditions = 0U;
    float bestSpeedSpan = 0.0F;
    float bestDirectionSpan = 0.0F;
    for (std::size_t i = 0U; i < m_categories.size(); ++i) {
        const MovementCategory& category = m_categories[i];
        if (!MovementContains(category, state)) {
            continue;
        }
        const std::size_t conditions = category.conditions.size();
        const float speedSpan = category.hasSpeed ? category.speedMax - category.speedMin : kMaximumSpeed + 1.0F;
        const float directionSpan = DirectionSpan(category);
        const bool narrower = conditions != bestConditions ? conditions > bestConditions
                              : speedSpan != bestSpeedSpan ? speedSpan < bestSpeedSpan
                                                           : directionSpan < bestDirectionSpan;
        if (best < 0 || narrower) {
            best = static_cast<int>(i);
            bestConditions = conditions;
            bestSpeedSpan = speedSpan;
            bestDirectionSpan = directionSpan;
        }
    }
    return best;
}

namespace {

[[nodiscard]] std::string Number(const double value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%g", value);
    return buffer;
}

[[nodiscard]] bool RangesTouch(const double aMin, const double aMax, const double bMin, const double bMax) noexcept {
    return std::max(aMin, bMin) <= std::min(aMax, bMax);
}

} // namespace

std::string FormatMovementCategory(const MovementCategory& category) {
    std::string text;
    const auto add = [&](const std::string& part) { text += (text.empty() ? "" : "; ") + part; };
    if (category.hasSpeed) {
        add("speed=" + Number(category.speedMin) + ".." + Number(category.speedMax));
    }
    if (category.hasDirection) {
        add("direction=" + Number(category.directionMin) + ".." + Number(category.directionMax));
    }
    for (const MovementCondition& condition : category.conditions) {
        add("param." + condition.parameter + "=" + Number(condition.min) + ".." + Number(condition.max));
    }
    if (!category.tags.empty()) {
        std::string tags;
        for (const std::string& tag : category.tags) {
            tags += (tags.empty() ? "" : ",") + tag;
        }
        add("tags=" + tags);
    }
    return text;
}

bool MovementCategoriesOverlap(const MovementCategory& a, const MovementCategory& b) {
    if (a.hasSpeed && b.hasSpeed && !RangesTouch(a.speedMin, a.speedMax, b.speedMin, b.speedMax)) {
        return false;
    }
    if (a.hasDirection && b.hasDirection) {
        // Two arcs of a circle touch when one of them holds an end of the other.
        const auto holds = [](const MovementCategory& arc, const float degrees) { return InDirection(arc, degrees, 0.0F); };
        if (!holds(a, b.directionMin) && !holds(a, b.directionMax) && !holds(b, a.directionMin) && !holds(b, a.directionMax)) {
            return false;
        }
    }
    for (const MovementCondition& left : a.conditions) {
        for (const MovementCondition& right : b.conditions) {
            if (left.parameter == right.parameter && !RangesTouch(left.min, left.max, right.min, right.max)) {
                return false;
            }
        }
    }
    return true;
}

std::vector<std::pair<std::size_t, std::size_t>> AmbiguousMovementCategories(const std::vector<MovementCategory>& categories) {
    std::vector<std::pair<std::size_t, std::size_t>> pairs;
    for (std::size_t i = 0U; i < categories.size(); ++i) {
        for (std::size_t j = i + 1U; j < categories.size(); ++j) {
            const MovementCategory& a = categories[i];
            const MovementCategory& b = categories[j];
            const float aSpeed = a.hasSpeed ? a.speedMax - a.speedMin : kMaximumSpeed + 1.0F;
            const float bSpeed = b.hasSpeed ? b.speedMax - b.speedMin : kMaximumSpeed + 1.0F;
            if (a.conditions.size() == b.conditions.size() && aSpeed == bSpeed && DirectionSpan(a) == DirectionSpan(b) &&
                MovementCategoriesOverlap(a, b)) {
                pairs.emplace_back(i, j);
            }
        }
    }
    return pairs;
}

MovementInput MovementInputOf(const float x, const float z) noexcept {
    MovementInput input;
    if (!std::isfinite(x) || !std::isfinite(z)) {
        return input;
    }
    input.speed = std::sqrt(x * x + z * z);
    input.directionDegrees = input.speed > 1.0e-4F ? std::atan2(x, z) * (180.0F / std::numbers::pi_v<float>) : 0.0F;
    return input;
}

} // namespace AE::PoseDrive
