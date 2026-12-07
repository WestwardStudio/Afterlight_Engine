// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_movement.h"

#include <limits>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

MovementCategory Make(const char* id, const char* text) {
    MovementParseResult parsed = ParseMovementCategory(id, text);
    EXPECT_EQ(parsed.problem, "") << text;
    return parsed.category;
}

MovementState Velocity(const float speed, const float direction) {
    MovementState state;
    state.hasVelocity = true;
    state.speed = speed;
    state.directionDegrees = direction;
    return state;
}

TEST(PoseDriveMovement, AFormattedCategoryReadsBackAsTheSameCategory) {
    for (const char* text : {"speed=0.2..1.6; direction=-45..45; tags=walk,jog", "param.sliding=1..1; tags=slide",
                             "speed=0..6; direction=150..-150; param.env.wallDistance=0.2..1; tags=a"}) {
        const MovementCategory category = Make("c", text);
        const std::string formatted = FormatMovementCategory(category);
        const MovementParseResult again = ParseMovementCategory("c", formatted);
        ASSERT_EQ(again.problem, "") << formatted;
        EXPECT_EQ(FormatMovementCategory(again.category), formatted);
        EXPECT_EQ(again.category.speedMin, category.speedMin);
        EXPECT_EQ(again.category.conditions.size(), category.conditions.size());
        EXPECT_EQ(again.category.tags, category.tags);
    }
}

TEST(PoseDriveMovement, CategoriesThatCanBothFitAreFoundAndOnlyEquallySpecificOnesAreAmbiguous) {
    const MovementCategory walk = Make("walk", "speed=0..1; tags=a");
    const MovementCategory jog = Make("jog", "speed=0.5..1.5; tags=a");
    const MovementCategory run = Make("run", "speed=2..6; tags=a");
    const MovementCategory any = Make("any", "speed=0..10; tags=a");
    EXPECT_TRUE(MovementCategoriesOverlap(walk, jog));
    EXPECT_FALSE(MovementCategoriesOverlap(walk, run));
    EXPECT_TRUE(MovementCategoriesOverlap(walk, any));
    // walk and jog are both 1 m/s wide, so declaration order alone would pick; "any" is wider, so it never ties.
    const auto pairs = AmbiguousMovementCategories({walk, jog, run, any});
    ASSERT_EQ(pairs.size(), 1U);
    EXPECT_EQ(pairs[0], (std::pair<std::size_t, std::size_t>{0U, 1U}));
    // Directions are arcs: 150..-150 is behind, and does not touch the front.
    EXPECT_FALSE(MovementCategoriesOverlap(Make("front", "direction=-45..45; tags=a"), Make("back", "direction=150..-150; tags=a")));
    EXPECT_TRUE(MovementCategoriesOverlap(Make("side", "direction=100..180; tags=a"), Make("back", "direction=150..-150; tags=a")));
    // A parameter the other does not read does not separate them; the same parameter with disjoint ranges does.
    EXPECT_TRUE(MovementCategoriesOverlap(Make("a", "param.x=0..1; tags=a"), Make("b", "speed=0..1; tags=a")));
    EXPECT_FALSE(MovementCategoriesOverlap(Make("a", "param.x=0..1; tags=a"), Make("b", "param.x=2..3; tags=a")));
}

TEST(PoseDriveMovement, ACategoryIsReadFromText) {
    const MovementCategory category = Make("walk", " speed = 0.2..1.6 ; direction=-45..45; tags=walk, jog ");
    EXPECT_EQ(category.id, "walk");
    EXPECT_FLOAT_EQ(category.speedMin, 0.2F);
    EXPECT_FLOAT_EQ(category.speedMax, 1.6F);
    EXPECT_TRUE(category.hasDirection);
    EXPECT_FLOAT_EQ(category.directionMin, -45.0F);
    EXPECT_FLOAT_EQ(category.directionMax, 45.0F);
    EXPECT_EQ(category.tags, (std::vector<std::string>{"walk", "jog"}));
}

TEST(PoseDriveMovement, TheTextIsStrict) {
    EXPECT_NE(ParseMovementCategory("", "speed=0..1").problem, "");
    EXPECT_NE(ParseMovementCategory("a", "").problem, "") << "something must say when it applies";
    EXPECT_NE(ParseMovementCategory("a", "tags=x").problem, "");
    EXPECT_NE(ParseMovementCategory("a", "param.x=2..1").problem, "");
    EXPECT_NE(ParseMovementCategory("a", "param.=1").problem, "");
    EXPECT_NE(ParseMovementCategory("a", "param.x=1;param.x=2").problem, "");
    EXPECT_NE(ParseMovementCategory("a", "param.x=high").problem, "");
    EXPECT_NE(ParseMovementCategory("a", "speed=1..0").problem, "");
    EXPECT_NE(ParseMovementCategory("a", "speed=-1..0").problem, "");
    EXPECT_NE(ParseMovementCategory("a", "speed=0..1000").problem, "");
    EXPECT_NE(ParseMovementCategory("a", "speed=0..1;speed=0..2").problem, "");
    EXPECT_NE(ParseMovementCategory("a", "speed=0..x").problem, "");
    EXPECT_NE(ParseMovementCategory("a", "speed=0..1;direction=-200..0").problem, "");
    EXPECT_NE(ParseMovementCategory("a", "speed=0..1;colour=red").problem, "");
    EXPECT_NE(ParseMovementCategory("a", "speed=0..1;tags=a;tags=b").problem, "");
    EXPECT_NE(ParseMovementCategory("a", "speed=0..1;nonsense").problem, "");
    EXPECT_EQ(ParseMovementCategory("a", "speed=0..1").problem, "") << "tags are checked against a schema, not here";
    EXPECT_EQ(ParseMovementCategory("a", "param.sliding=1").problem, "") << "a category can be about a parameter alone";
    EXPECT_EQ(ParseMovementCategory("a", "direction=-10..10").problem, "");
}

TEST(PoseDriveMovement, ADirectionRangeMayGoThroughOneEighty) {
    const MovementCategory behind = Make("back", "speed=0..5;direction=150..-150");
    EXPECT_TRUE(MovementContains(behind, Velocity(1.0F, 180.0F)));
    EXPECT_TRUE(MovementContains(behind, Velocity(1.0F, 160.0F)));
    EXPECT_TRUE(MovementContains(behind, Velocity(1.0F, -170.0F)));
    EXPECT_FALSE(MovementContains(behind, Velocity(1.0F, 0.0F)));
    EXPECT_FALSE(MovementContains(behind, Velocity(1.0F, 90.0F)));
    EXPECT_TRUE(MovementContains(behind, Velocity(1.0F, 140.0F), MovementMargins{0.0F, 15.0F, 0.0F})) << "a margin widens it";
}

TEST(PoseDriveMovement, ThePlayerIsPutInTheNarrowestCategoryThatFits) {
    MovementSelector selector;
    std::string problem;
    ASSERT_TRUE(selector.Add(Make("any", "speed=0..10"), problem));
    ASSERT_TRUE(selector.Add(Make("walk", "speed=0.2..1.6"), problem));
    ASSERT_TRUE(selector.Add(Make("walkLeft", "speed=0.2..1.6;direction=-90..-45"), problem));
    EXPECT_EQ(selector.Select(Velocity(1.0F, 0.0F), -1, MovementMargins{0.0F, 0.0F, 0.0F}), 1);
    EXPECT_EQ(selector.Select(Velocity(1.0F, -60.0F), -1, MovementMargins{0.0F, 0.0F, 0.0F}), 2) << "same speed span, the narrower direction wins";
    EXPECT_EQ(selector.Select(Velocity(5.0F, 0.0F), -1, MovementMargins{0.0F, 0.0F, 0.0F}), 0);
    EXPECT_EQ(selector.Select(Velocity(20.0F, 0.0F), -1, MovementMargins{0.0F, 0.0F, 0.0F}), -1) << "no category fits";
    EXPECT_EQ(selector.Select(Velocity(std::numeric_limits<float>::quiet_NaN(), 0.0F), -1, MovementMargins{0.0F, 0.0F, 0.0F}), -1);
}

TEST(PoseDriveMovement, ACategoryCanBeAboutGraphParametersAlone) {
    MovementSelector selector;
    std::string problem;
    ASSERT_TRUE(selector.Add(Make("run", "speed=1..6"), problem));
    ASSERT_TRUE(selector.Add(Make("slide", "speed=1..6;param.sliding=1"), problem));
    ASSERT_TRUE(selector.Add(Make("jump", "param.airborne=1..3"), problem));
    EXPECT_FALSE(selector.Categories()[2].hasSpeed);
    EXPECT_FALSE(selector.UsesVelocity() == false) << "the first two read the velocity";
    double sliding = 0.0;
    double airborne = 0.0;
    MovementState state = Velocity(3.0F, 0.0F);
    state.number = [&](const std::string& name, double& out) {
        if (name == "sliding") {
            out = sliding;
            return true;
        }
        if (name == "airborne") {
            out = airborne;
            return true;
        }
        return false;
    };
    EXPECT_EQ(selector.Select(state, -1, {}), 0);
    sliding = 1.0;
    EXPECT_EQ(selector.Select(state, -1, {}), 1) << "more conditions is more specific";
    sliding = 0.0;
    airborne = 2.0;
    EXPECT_EQ(selector.Select(state, -1, {}), 2) << "a jump phase needs no speed; the one with a condition wins";
    state.hasVelocity = false;
    EXPECT_EQ(selector.Select(state, -1, {}), 2) << "no velocity: only the parameter categories can fit";
    state.number = nullptr;
    EXPECT_EQ(selector.Select(state, -1, {}), -1) << "a parameter the graph lacks is a condition not met";
    airborne = 3.2;
    state.number = [&](const std::string& name, double& out) { out = airborne; return name == "airborne"; };
    EXPECT_EQ(selector.Select(state, 2, MovementMargins{0.0F, 0.0F, 0.5F}), 2) << "kept within the parameter margin";
    EXPECT_EQ(selector.Select(state, 2, {}), -1);
}

TEST(PoseDriveMovement, ATieGoesToTheOneDeclaredFirst) {
    MovementSelector selector;
    std::string problem;
    ASSERT_TRUE(selector.Add(Make("first", "speed=0..2"), problem));
    ASSERT_TRUE(selector.Add(Make("second", "speed=1..3"), problem));
    EXPECT_EQ(selector.Select(Velocity(1.5F, 0.0F), -1, MovementMargins{0.0F, 0.0F, 0.0F}), 0);
}

TEST(PoseDriveMovement, TheCurrentCategoryIsKeptWithinTheMargin) {
    MovementSelector selector;
    std::string problem;
    ASSERT_TRUE(selector.Add(Make("walk", "speed=0..1.5"), problem));
    ASSERT_TRUE(selector.Add(Make("run", "speed=1.5..6"), problem));
    EXPECT_EQ(selector.Select(Velocity(1.55F, 0.0F), 0, MovementMargins{0.1F, 0.0F, 0.0F}), 0) << "hovering at the boundary does not flicker";
    EXPECT_EQ(selector.Select(Velocity(1.7F, 0.0F), 0, MovementMargins{0.1F, 0.0F, 0.0F}), 1);
    EXPECT_EQ(selector.Select(Velocity(1.55F, 0.0F), 0, MovementMargins{0.0F, 0.0F, 0.0F}), 1) << "no margin, no hold";
}

TEST(PoseDriveMovement, ADuplicateIdIsRefused) {
    MovementSelector selector;
    std::string problem;
    ASSERT_TRUE(selector.Add(Make("walk", "speed=0..1"), problem));
    EXPECT_FALSE(selector.Add(Make("walk", "speed=1..2"), problem));
    EXPECT_NE(problem, "");
    EXPECT_EQ(selector.Categories().size(), 1U);
}

TEST(PoseDriveMovement, AVelocityIsSpeedAndDirection) {
    const MovementInput ahead = MovementInputOf(0.0F, 2.0F);
    EXPECT_FLOAT_EQ(ahead.speed, 2.0F);
    EXPECT_NEAR(ahead.directionDegrees, 0.0F, 1.0e-4F);
    EXPECT_NEAR(MovementInputOf(1.0F, 0.0F).directionDegrees, 90.0F, 1.0e-3F);
    EXPECT_NEAR(MovementInputOf(0.0F, -1.0F).directionDegrees, 180.0F, 1.0e-3F);
    EXPECT_EQ(MovementInputOf(0.0F, 0.0F).directionDegrees, 0.0F);
}

} // namespace
} // namespace AE::PoseDrive
