// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace AE::PoseDrive {

// Movement categories are data, not code: a game or a graph says "walk is 0.2 to 1.6 m/s, any direction, tagged
// walk" or "slide is when the parameter `sliding` is 1, tagged slide", and the selector turns what the game says (a
// planar velocity in the character's frame and any named numbers of the graph) into the category it falls in. A
// category can be a kind of locomotion, a jump phase, a traversal, an interaction, a transition: nothing here knows
// a category's name, its meaning or how many there are; what it selects is poses by tag.

/// A named number of the graph that must be inside a range, inclusive.
struct MovementCondition final {
    std::string parameter;
    double min = 0.0;
    double max = 0.0;
};

struct MovementCategory final {
    std::string id;
    /// Metres per second, inclusive. Without it every speed fits.
    bool hasSpeed = false;
    float speedMin = 0.0F;
    float speedMax = 0.0F;
    /// Degrees of the velocity from where the character faces (0 ahead, positive to its +X side, -180..180). A range
    /// whose first end is larger than its second goes through 180 (for example 150..-150 is behind). Without one
    /// the category takes every direction.
    bool hasDirection = false;
    float directionMin = -180.0F;
    float directionMax = 180.0F;
    /// Graph parameters that must all be inside their ranges.
    std::vector<MovementCondition> conditions;
    /// The schema tags a pose must carry (any of them) to serve the category.
    std::vector<std::string> tags;
};

/// What the game says now.
struct MovementState final {
    /// Whether `speed` and `directionDegrees` are known (a category that reads them cannot fit without).
    bool hasVelocity = false;
    float speed = 0.0F;
    float directionDegrees = 0.0F;
    /// The graph's number of that name, or false when it has none (a condition on it is then not met).
    std::function<bool(const std::string& name, double& out)> number;
};

struct MovementMargins final {
    /// m/s, degrees, and the parameters' own unit: how far past its limits the current category is kept.
    float speed = 0.0F;
    float direction = 0.0F;
    float parameter = 0.0F;
};

struct MovementParseResult final {
    MovementCategory category;
    /// Empty when the text is valid.
    std::string problem;
};

/// Reads "speed=0.2..1.6; direction=-45..45; param.sliding=1; param.height=0.5..2; tags=walk,jog". Strict: at least
/// one of speed, direction or a param, every key once, unknown keys, extra text and out-of-range numbers are
/// problems. A param takes `min..max` or one number.
[[nodiscard]] MovementParseResult ParseMovementCategory(std::string_view id, std::string_view text);

struct MovementConditionResult final {
    MovementCondition condition;
    /// Empty when the text is valid.
    std::string problem;
};

/// Reads one requirement, "env.wallDistance=0.2..1.0" or "sliding=1": a number of the graph and the range it must be in.
/// A clip carries these (it can only be played where its requirements hold), as a category carries `param.` ones.
[[nodiscard]] MovementConditionResult ParseRequirement(std::string_view text);

/// Whether the state is inside a category, its limits widened by the margins.
[[nodiscard]] bool MovementContains(const MovementCategory& category, const MovementState& state,
                                    const MovementMargins& margins = {});

/// The text `ParseMovementCategory` reads back as the same category ("speed=0.2..1.6; direction=-45..45; param.x=1;
/// tags=walk,jog").
[[nodiscard]] std::string FormatMovementCategory(const MovementCategory& category);

/// Whether some state fits both categories (a category without a speed, direction or parameter the other reads takes
/// every value of it).
[[nodiscard]] bool MovementCategoriesOverlap(const MovementCategory& a, const MovementCategory& b);

/// Pairs (indices) of categories that overlap and are equally specific (same number of parameters, same speed span,
/// same direction span), so the selector would choose between them by declaration order alone.
[[nodiscard]] std::vector<std::pair<std::size_t, std::size_t>> AmbiguousMovementCategories(const std::vector<MovementCategory>& categories);

class MovementSelector final {
public:
    /// False (and the reason in `problem`) for a duplicate id or an invalid category.
    [[nodiscard]] bool Add(MovementCategory category, std::string& problem);

    [[nodiscard]] const std::vector<MovementCategory>& Categories() const noexcept {
        return m_categories;
    }

    /// Whether any category reads the velocity.
    [[nodiscard]] bool UsesVelocity() const noexcept;

    /// The category of a state: -1 for none. The `current` one is kept while the state stays within its limits
    /// widened by the margins (so a speed hovering at a boundary does not flicker); otherwise the categories that
    /// contain it compete and the most specific wins (most conditions, then the smaller speed span, then the
    /// smaller direction span), and a tie goes to the one declared first.
    [[nodiscard]] int Select(const MovementState& state, int current, const MovementMargins& margins) const;

private:
    std::vector<MovementCategory> m_categories;
};

/// The velocity (x sideways, z ahead) as speed and direction in degrees.
struct MovementInput final {
    float speed = 0.0F;
    float directionDegrees = 0.0F;
};
[[nodiscard]] MovementInput MovementInputOf(float x, float z) noexcept;

} // namespace AE::PoseDrive
