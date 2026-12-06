// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_interaction_search.h"

#include <cmath>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

constexpr float kHalfPi = std::numbers::pi_v<float> / 2.0F;

TraversalCondition Range(const std::string& name, const double min, const double max) {
    TraversalCondition condition;
    condition.name = name;
    condition.hasMin = condition.hasMax = true;
    condition.min = min;
    condition.max = max;
    return condition;
}

std::shared_ptr<const InteractionSet> MakeSet(const std::string& id, std::vector<TraversalCondition> start, const std::string& leader = "giver") {
    auto set = std::make_shared<InteractionSet>();
    set->id = id;
    set->leader = leader;
    set->roles = {InteractionRole{"giver", "give", PlanarPose{}, {}}, InteractionRole{"taker", "take", PlanarPose{}, {}}};
    set->start = std::move(start);
    return set;
}

PlanarPose At(const float x, const float y, const float z, const float yaw) {
    return PlanarPose{{x, y, z}, yaw};
}

TEST(InteractionSearchTest, ThePartnerIsMeasuredFromTheLeadersPoseAndFacing) {
    // The leader faces +Z; the partner stands 2 m ahead, 1 m up, facing back.
    PartnerNumbers ahead = MeasurePartner(At(0, 0, 0, 0.0F), At(0, 1, 2, std::numbers::pi_v<float>));
    EXPECT_NEAR(ahead.distance, 2.0F, 1e-5F);
    EXPECT_NEAR(ahead.height, 1.0F, 1e-5F);
    EXPECT_NEAR(ahead.bearing, 0.0F, 1e-5F);
    EXPECT_NEAR(std::fabs(ahead.facing), std::numbers::pi_v<float>, 1e-4F);
    // On the leader's right (+X when facing +Z): the bearing is positive.
    EXPECT_NEAR(MeasurePartner(At(0, 0, 0, 0.0F), At(3, 0, 0, 0.0F)).bearing, kHalfPi, 1e-5F);
    EXPECT_NEAR(MeasurePartner(At(0, 0, 0, 0.0F), At(-3, 0, 0, 0.0F)).bearing, -kHalfPi, 1e-5F);
    // The leader turned to face +X: a partner at +X is now straight ahead, one at +Z is on the left.
    EXPECT_NEAR(MeasurePartner(At(0, 0, 0, kHalfPi), At(3, 0, 0, 0.0F)).bearing, 0.0F, 1e-5F);
    EXPECT_NEAR(MeasurePartner(At(0, 0, 0, kHalfPi), At(0, 0, 3, 0.0F)).bearing, -kHalfPi, 1e-5F);
    // On the same spot there is no direction.
    EXPECT_EQ(MeasurePartner(At(1, 0, 1, 0.0F), At(1, 0, 1, 0.0F)).bearing, 0.0F);
}

TEST(InteractionSearchTest, PartnerNumbersAreReadByName) {
    const PartnerNumbers numbers{2.0F, 0.5F, 0.25F, -0.75F};
    double value = 0.0;
    ASSERT_TRUE(PartnerNumber(numbers, "partner.distance", value));
    EXPECT_EQ(value, 2.0);
    ASSERT_TRUE(PartnerNumber(numbers, "partner.height", value));
    EXPECT_EQ(value, 0.5);
    ASSERT_TRUE(PartnerNumber(numbers, "partner.bearing", value));
    EXPECT_EQ(value, 0.25);
    ASSERT_TRUE(PartnerNumber(numbers, "partner.facing", value));
    EXPECT_EQ(value, -0.75);
    ASSERT_TRUE(PartnerNumber(numbers, "partner.angle", value));
    EXPECT_EQ(value, 0.25) << "the size of the bearing";
    ASSERT_TRUE(PartnerNumber(numbers, "partner.turn", value));
    EXPECT_EQ(value, 0.75) << "the size of the facing, whichever side";
    EXPECT_FALSE(PartnerNumber(numbers, "partner.speed", value));
    EXPECT_FALSE(PartnerNumber(numbers, "speed", value));
}

TEST(InteractionSearchTest, OnlyTheSetsWhoseConditionsHoldFit) {
    const std::vector<std::shared_ptr<const InteractionSet>> sets{
        MakeSet("near", {Range("partner.distance", 0.0, 1.0)}), MakeSet("mid", {Range("partner.distance", 1.0, 3.0)}),
        MakeSet("open", {})};
    const PairSearch search = SearchPair(sets, At(0, 0, 0, 0.0F), At(0, 0, 2, 0.0F), false, {});
    ASSERT_EQ(search.candidates.size(), 2U);
    EXPECT_EQ(search.candidates[0].set->id, "open") << "no conditions: always fits, infinite margin, first";
    EXPECT_TRUE(std::isinf(search.candidates[0].margin));
    EXPECT_EQ(search.candidates[1].set->id, "mid");
    EXPECT_NEAR(search.candidates[1].margin, 1.0, 1e-5) << "2 m is 1 m from either limit";
    EXPECT_TRUE(search.missingNumbers.empty());
    EXPECT_TRUE(search.problem.empty());
}

TEST(InteractionSearchTest, TheMostComfortableFitComesFirstAndATieGoesById) {
    const std::vector<std::shared_ptr<const InteractionSet>> sets{
        MakeSet("wide", {Range("partner.distance", 0.0, 10.0)}), MakeSet("tight", {Range("partner.distance", 1.5, 2.5)}),
        MakeSet("b-same", {Range("partner.distance", 1.0, 3.0)}), MakeSet("a-same", {Range("partner.distance", 1.0, 3.0)})};
    const PairSearch search = SearchPair(sets, At(0, 0, 0, 0.0F), At(0, 0, 2, 0.0F), false, {});
    ASSERT_EQ(search.candidates.size(), 4U);
    EXPECT_EQ(search.candidates[0].set->id, "wide");
    EXPECT_EQ(search.candidates[1].set->id, "a-same");
    EXPECT_EQ(search.candidates[2].set->id, "b-same");
    EXPECT_EQ(search.candidates[3].set->id, "tight");
}

TEST(InteractionSearchTest, TheLeaderTakesTheLeadersRoleAndEitherCanLeadWhenAsked) {
    // Fits only when the partner is on the leader's right, within 3 m.
    const std::vector<std::shared_ptr<const InteractionSet>> sets{
        MakeSet("side", {Range("partner.distance", 0.0, 3.0), Range("partner.bearing", 0.5, 2.5)}, "taker")};
    const PlanarPose first = At(0, 0, 0, 0.0F);
    const PlanarPose second = At(2, 0, 0, 0.0F);
    const PairSearch only = SearchPair(sets, first, second, false, {});
    ASSERT_EQ(only.candidates.size(), 1U);
    EXPECT_TRUE(only.candidates[0].firstLeads);
    EXPECT_EQ(only.candidates[0].leaderRole, "taker") << "the set names its leader";
    EXPECT_EQ(only.candidates[0].partnerRole, "giver");
    // Seen from the second character the first is on the left, so it does not fit as a leader.
    const PairSearch either = SearchPair(sets, first, second, true, {});
    ASSERT_EQ(either.candidates.size(), 1U);
    EXPECT_TRUE(either.candidates[0].firstLeads);
    // Swapped, only the second can lead.
    const PairSearch swapped = SearchPair(sets, second, first, true, {});
    ASSERT_EQ(swapped.candidates.size(), 1U);
    EXPECT_FALSE(swapped.candidates[0].firstLeads);
    EXPECT_TRUE(SearchPair(sets, second, first, false, {}).candidates.empty());
}

TEST(InteractionSearchTest, GraphNumbersAreAskedAndAMissingOneIsSaid) {
    const std::vector<std::shared_ptr<const InteractionSet>> sets{MakeSet("calm", {Range("speed", 0.0, 1.0), Range("partner.distance", 0.0, 3.0)})};
    const PlanarPose first = At(0, 0, 0, 0.0F);
    const PlanarPose second = At(0, 0, 2, 0.0F);
    const PairSearch none = SearchPair(sets, first, second, false, {});
    EXPECT_TRUE(none.candidates.empty());
    ASSERT_EQ(none.missingNumbers.size(), 1U);
    EXPECT_EQ(none.missingNumbers[0], "speed");
    const auto slow = [](const std::string& name, double& value) {
        value = 0.5;
        return name == "speed";
    };
    EXPECT_EQ(SearchPair(sets, first, second, false, slow).candidates.size(), 1U);
    const auto fast = [](const std::string& name, double& value) {
        value = 4.0;
        return name == "speed";
    };
    const PairSearch tooFast = SearchPair(sets, first, second, false, fast);
    EXPECT_TRUE(tooFast.candidates.empty());
    EXPECT_TRUE(tooFast.missingNumbers.empty());
}

TEST(InteractionSearchTest, OnlyPairsAreConsideredAndBadPosesFitNothing) {
    auto three = std::make_shared<InteractionSet>(*MakeSet("trio", {}));
    three->roles.push_back(InteractionRole{"third", "watch", PlanarPose{}, {}});
    const std::vector<std::shared_ptr<const InteractionSet>> sets{three, MakeSet("pair", {})};
    const PairSearch search = SearchPair(sets, At(0, 0, 0, 0.0F), At(0, 0, 1, 0.0F), false, {});
    ASSERT_EQ(search.candidates.size(), 1U);
    EXPECT_EQ(search.candidates[0].set->id, "pair");
    ASSERT_EQ(search.skipped.size(), 1U);
    EXPECT_NE(search.skipped[0].find("trio"), std::string::npos);
    const PairSearch bad = SearchPair(sets, At(0, 0, 0, 0.0F), At(std::numeric_limits<float>::quiet_NaN(), 0, 1, 0.0F), false, {});
    EXPECT_TRUE(bad.candidates.empty());
    EXPECT_FALSE(bad.problem.empty());
}

} // namespace
} // namespace AE::PoseDrive
