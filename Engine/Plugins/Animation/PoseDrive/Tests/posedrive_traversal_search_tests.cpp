// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_traversal_search.h"

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

TraversalCondition Between(const std::string& name, const double min, const double max) {
    TraversalCondition condition;
    condition.name = name;
    condition.hasMin = condition.hasMax = true;
    condition.min = min;
    condition.max = max;
    return condition;
}

TraversalRules Rules() {
    TraversalRules set;
    set.id = "parkour";
    set.rules = {TraversalRule{"hop", {Between("obstacle.height", 0.1, 0.6)}, {"hop"}},
                 TraversalRule{"vault", {Between("obstacle.height", 0.4, 1.4)}, {"vault"}},
                 TraversalRule{"mantle", {Between("obstacle.height", 1.2, 2.5)}, {"mantle"}}};
    return set;
}

/// Four clips: 0 serves hop, 1 and 2 serve vault, 3 serves mantle.
TraversalCoverage Coverage() {
    TraversalCoverage coverage;
    coverage.rules.resize(3U);
    const std::vector<std::vector<std::uint8_t>> serving{{1U, 0U, 0U, 0U}, {0U, 1U, 1U, 0U}, {0U, 0U, 0U, 1U}};
    for (std::size_t i = 0U; i < 3U; ++i) {
        coverage.rules[i].rule = i;
        coverage.rules[i].ruleId = Rules().rules[i].id;
        coverage.rules[i].serving = serving[i];
        coverage.rules[i].servingCount = i == 1U ? 2U : 1U;
    }
    return coverage;
}

TraversalNumberFn Height(const double height) {
    return [height](const std::string& name, double& out) {
        if (name == "obstacle.height") {
            out = height;
            return true;
        }
        return false;
    };
}

TEST(TraversalSearchTest, NothingFittingLeavesTheSearchAlone) {
    const TraversalPlan plan = PlanTraversal(Rules(), Coverage(), Height(5.0), {}, 4U);
    EXPECT_FALSE(plan.active);
    EXPECT_TRUE(plan.usable.empty());
    EXPECT_EQ(plan.allowed, std::vector<std::uint8_t>(4U, 0U));
    EXPECT_NE(plan.note.find("no traversal rule fits"), std::string::npos);
}

TEST(TraversalSearchTest, OnlyTheClipsOfTheFittingRuleCanBeChosen) {
    const TraversalPlan plan = PlanTraversal(Rules(), Coverage(), Height(0.9), {}, 4U);
    ASSERT_TRUE(plan.active);
    ASSERT_EQ(plan.usable.size(), 1U);
    EXPECT_EQ(plan.usable[0].id, "vault");
    EXPECT_EQ(plan.allowed, (std::vector<std::uint8_t>{0U, 1U, 1U, 0U}));
    EXPECT_NE(plan.note.find("vault"), std::string::npos);
}

TEST(TraversalSearchTest, RulesThatOverlapAreOrderedByHowComfortablyTheyFit) {
    const TraversalPlan plan = PlanTraversal(Rules(), Coverage(), Height(1.25), {}, 4U);
    ASSERT_TRUE(plan.active);
    ASSERT_EQ(plan.usable.size(), 2U);
    EXPECT_EQ(plan.usable[0].id, "vault") << "1.25 is 0.15 inside vault and 0.05 inside mantle";
    EXPECT_EQ(plan.allowed, (std::vector<std::uint8_t>{0U, 1U, 1U, 1U})) << "both rules' clips are allowed";
    EXPECT_NE(plan.note.find("+1 more"), std::string::npos);

    const TraversalPlan better = PlanTraversal(Rules(), Coverage(), Height(1.3), {}, 4U);
    ASSERT_GE(better.usable.size(), 1U);
    for (std::size_t i = 1U; i < better.usable.size(); ++i) {
        EXPECT_GE(better.usable[i - 1U].margin, better.usable[i].margin);
    }
}

TEST(TraversalSearchTest, AClipTheSituationRefusesIsLeftOut) {
    const auto feasible = [](const std::uint32_t clip) { return clip != 1U; };
    const TraversalPlan plan = PlanTraversal(Rules(), Coverage(), Height(0.9), feasible, 4U);
    ASSERT_TRUE(plan.active);
    EXPECT_EQ(plan.allowed, (std::vector<std::uint8_t>{0U, 0U, 1U, 0U}));
}

TEST(TraversalSearchTest, ARuleThatFitsButCannotBePlayedIsSaidAndNothingIsLimited) {
    const auto feasible = [](const std::uint32_t clip) { return clip == 0U; };
    const TraversalPlan plan = PlanTraversal(Rules(), Coverage(), Height(0.9), feasible, 4U);
    EXPECT_FALSE(plan.active);
    ASSERT_EQ(plan.unplayable.size(), 1U);
    EXPECT_EQ(plan.unplayable[0], "vault");
    EXPECT_NE(plan.note.find("no clip can play it"), std::string::npos);
}

TEST(TraversalSearchTest, ANumberTheCallerDoesNotHaveIsReported) {
    const TraversalPlan plan = PlanTraversal(Rules(), Coverage(), [](const std::string&, double&) { return false; }, {}, 4U);
    EXPECT_FALSE(plan.active);
    EXPECT_FALSE(plan.missingNumbers.empty());
    EXPECT_EQ(plan.missingNumbers[0], "obstacle.height");
}

TEST(TraversalSearchTest, ACoverageShorterThanTheRulesDoesNotReadPastIt) {
    TraversalCoverage coverage;   // no rules at all
    const TraversalPlan plan = PlanTraversal(Rules(), coverage, Height(0.9), {}, 4U);
    EXPECT_FALSE(plan.active);
    EXPECT_EQ(plan.unplayable.size(), 1U);
}

TEST(TraversalSearchTest, ShapeNamesComeFromTheShapeAndTheRestFromTheOtherSource) {
    SurroundingShape shape;
    shape.obstacle.present = true;
    shape.obstacle.height = 0.8F;
    const TraversalNumberFn numbers = ShapeNumbers(shape, [](const std::string& name, double& out) {
        if (name == "env.groundHeight") {
            out = 2.0;
            return true;
        }
        return false;
    });
    double value = 0.0;
    ASSERT_TRUE(numbers("obstacle.height", value));
    EXPECT_NEAR(value, 0.8, 1.0e-6);
    ASSERT_TRUE(numbers("obstacle.present", value));
    EXPECT_EQ(value, 1.0);
    ASSERT_TRUE(numbers("env.groundHeight", value));
    EXPECT_EQ(value, 2.0);
    EXPECT_FALSE(numbers("nothing", value));
    EXPECT_FALSE(ShapeNumbers(shape, {})("nothing", value)) << "with no other source an unknown name is just unknown";
}

} // namespace
} // namespace AE::PoseDrive
