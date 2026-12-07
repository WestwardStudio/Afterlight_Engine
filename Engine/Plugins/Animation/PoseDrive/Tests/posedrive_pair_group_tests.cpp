// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_pair_group.h"

#include <cmath>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

constexpr float kPi = std::numbers::pi_v<float>;

float Distance(const Math::Vector3& a, const Math::Vector3& b) {
    return std::hypot(std::hypot(a.x - b.x, a.y - b.y), a.z - b.z);
}

/// Two roles built around one anchor, each 0.6 m in front of it facing it; the giver's hand and the taker's hand are
/// 0.1 m apart in the clips, and the link says they should meet.
std::shared_ptr<InteractionSet> MakeSet() {
    auto set = std::make_shared<InteractionSet>();
    set->id = "handover";
    set->leader = "giver";
    set->roles = {InteractionRole{"giver", "give", PlanarPose{{0.0F, 0.0F, 0.6F}, 0.0F}, {InteractionContact{"hand", {0.3F, 1.0F, 0.7F}}}},
                  InteractionRole{"taker", "take", PlanarPose{{0.0F, 0.0F, 0.6F}, 0.0F}, {InteractionContact{"hand", {-0.3F, 1.0F, 0.8F}}}}};
    set->links = {ContactLink{"giver", "hand", "taker", "hand", 1.0F}};
    set->correction = CorrectionWindow{0.2F, 0.6F};
    return set;
}

std::vector<GroupMember> Members(const double giver = 2.0, const double taker = 3.0) {
    return {GroupMember{"giver", "ann", giver}, GroupMember{"taker", "bo", taker}};
}

TEST(PairGroupTest, AnchorBetweenIsTheMiddleFacingFromTheLeader) {
    const PlanarPose anchor = AnchorBetween(PlanarPose{{0.0F, 0.0F, 0.0F}, 0.0F}, PlanarPose{{2.0F, 1.0F, 0.0F}, 0.0F});
    EXPECT_NEAR(anchor.position.x, 1.0F, 1e-5F);
    EXPECT_NEAR(anchor.position.y, 0.5F, 1e-5F);
    EXPECT_NEAR(anchor.yaw, kPi / 2.0F, 1e-5F) << "from the leader toward +X";
    EXPECT_NEAR(AnchorBetween(PlanarPose{{1, 0, 1}, 0.7F}, PlanarPose{{1, 0, 1}, 0.0F}).yaw, 0.7F, 1e-6F) << "on one spot: the leader's facing";
}

TEST(PairGroupTest, EveryRoleMustHaveACharacterWithAClip) {
    const auto set = MakeSet();
    const PlanarPose anchor{};
    EXPECT_NE(PairGroup::Start(nullptr, Members(), anchor, 0.0).problem, "");
    EXPECT_NE(PairGroup::Start(set, {GroupMember{"giver", "ann", 2.0}}, anchor, 0.0).problem.find("taker"), std::string::npos);
    EXPECT_NE(PairGroup::Start(set, {GroupMember{"giver", "ann", 2.0}, GroupMember{"thief", "bo", 2.0}}, anchor, 0.0).problem.find("thief"), std::string::npos);
    EXPECT_NE(PairGroup::Start(set, {GroupMember{"giver", "ann", 2.0}, GroupMember{"taker", "ann", 2.0}}, anchor, 0.0).problem.find("two roles"), std::string::npos);
    EXPECT_NE(PairGroup::Start(set, {GroupMember{"giver", "ann", 2.0}, GroupMember{"giver", "bo", 2.0}}, anchor, 0.0).problem.find("twice"), std::string::npos);
    EXPECT_NE(PairGroup::Start(set, Members(0.0, 3.0), anchor, 0.0).problem.find("duration"), std::string::npos);
    EXPECT_NE(PairGroup::Start(set, Members(2.0, std::numeric_limits<double>::infinity()), anchor, 0.0).problem.find("duration"), std::string::npos);
    EXPECT_NE(PairGroup::Start(set, {GroupMember{"giver", "", 2.0}, GroupMember{"taker", "bo", 2.0}}, anchor, 0.0).problem.find("no character"), std::string::npos);
    EXPECT_NE(PairGroup::Start(set, Members(), PlanarPose{{std::numeric_limits<float>::quiet_NaN(), 0, 0}, 0.0F}, 0.0).problem, "");
    const auto good = PairGroup::Start(set, Members(), anchor, 0.0);
    EXPECT_EQ(good.problem, "");
    EXPECT_NE(good.group, nullptr);
}

TEST(PairGroupTest, ClipsAreTimedFromTheStartAndTheLongestOneEndsTheGroup) {
    const auto started = PairGroup::Start(MakeSet(), Members(2.0, 3.0), PlanarPose{}, 10.0);
    ASSERT_NE(started.group, nullptr);
    const PairGroup& group = *started.group;
    EXPECT_EQ(group.Duration(), 3.0);
    EXPECT_EQ(group.Progress("giver", 9.0), 0.0F) << "before the start";
    EXPECT_NEAR(group.Progress("giver", 11.0), 0.5F, 1e-6F);
    EXPECT_EQ(group.Progress("giver", 12.5), 1.0F) << "its clip has played";
    EXPECT_NEAR(group.Progress("taker", 12.5), 2.5F / 3.0F, 1e-6F);
    EXPECT_EQ(group.Progress("nobody", 11.0), 0.0F);
    EXPECT_FALSE(group.Finished(12.5));
    EXPECT_TRUE(group.Finished(13.0));
    EXPECT_EQ(group.Elapsed(9.0), 0.0);
    ASSERT_NE(group.MemberOfCharacter("bo"), nullptr);
    EXPECT_EQ(group.MemberOfCharacter("bo")->role, "taker");
    EXPECT_EQ(group.MemberOfRole("giver")->character, "ann");
    EXPECT_EQ(group.MemberOfCharacter("cy"), nullptr);
}

TEST(PairGroupTest, EveryClipIsPlacedSoItsAnchorLandsOnTheWorldAnchor) {
    const PlanarPose world{{4.0F, 0.0F, -2.0F}, 1.0F};
    const auto started = PairGroup::Start(MakeSet(), Members(), world, 0.0);
    ASSERT_NE(started.group, nullptr);
    for (const char* role : {"giver", "taker"}) {
        const PlanarPose root = started.group->BasePlacement(role);
        const PlanarPose landed = Compose(root, FindRole(started.group->Set(), role)->anchor);
        EXPECT_NEAR(Distance(landed.position, world.position), 0.0F, 1e-5F) << role;
        EXPECT_NEAR(WrapAngle(landed.yaw - world.yaw), 0.0F, 1e-5F) << role;
    }
}

TEST(PairGroupTest, TheFollowerMeetsTheLeadersContactAndTheLeaderStays) {
    const auto started = PairGroup::Start(MakeSet(), Members(), PlanarPose{}, 0.0);
    ASSERT_NE(started.group, nullptr);
    const PairGroup& group = *started.group;
    const InteractionSet& set = group.Set();
    const auto hand = [&](const char* role, const double now) {
        return TransformPoint(group.Placement(role, now), FindContact(*FindRole(set, role), "hand")->position);
    };
    // Before the window the hands are where the clips put them, apart; once it is over they meet.
    EXPECT_GT(Distance(hand("giver", 0.0), hand("taker", 0.0)), 0.1F);
    EXPECT_NEAR(Distance(hand("giver", 3.0), hand("taker", 3.0)), group.Residual("taker"), 1e-4F);
    EXPECT_LT(group.Residual("taker"), 1e-3F) << "one link, so the hands can meet exactly";
    // The leader never moves.
    for (const double now : {0.0, 0.5, 1.0, 2.0, 3.0}) {
        EXPECT_EQ(group.Placement("giver", now), group.BasePlacement("giver"));
    }
    EXPECT_EQ(group.Residual("giver"), 0.0F);
    EXPECT_TRUE(group.Uncorrected().empty());
}

TEST(PairGroupTest, TheCorrectionIsWorkedOffOverTheWindowOnly) {
    const auto started = PairGroup::Start(MakeSet(), Members(3.0, 3.0), PlanarPose{}, 0.0);
    ASSERT_NE(started.group, nullptr);
    const PairGroup& group = *started.group;
    // Window 0.2 to 0.6 of a 3 s clip: 0.6 s to 1.8 s.
    EXPECT_EQ(group.Placement("taker", 0.5), group.BasePlacement("taker")) << "before the window nothing is applied";
    const PlanarPose middle = group.Placement("taker", 1.2);
    EXPECT_GT(Distance(middle.position, group.BasePlacement("taker").position), 0.0F);
    const float full = Distance(group.Placement("taker", 1.8).position, group.BasePlacement("taker").position);
    EXPECT_GT(full, Distance(middle.position, group.BasePlacement("taker").position));
    EXPECT_EQ(group.Placement("taker", 2.5), group.Placement("taker", 1.8)) << "after it all of it stays";
}

TEST(PairGroupTest, LinksBetweenFollowersAreSaidNotCorrected) {
    auto set = MakeSet();
    set->roles.push_back(InteractionRole{"watcher", "watch", PlanarPose{{0.0F, 0.0F, 0.6F}, 0.0F}, {InteractionContact{"eye", {0.0F, 1.6F, 0.0F}}}});
    set->links.push_back(ContactLink{"taker", "hand", "watcher", "eye", 1.0F});
    const auto started = PairGroup::Start(set, {GroupMember{"giver", "ann", 2.0}, GroupMember{"taker", "bo", 2.0}, GroupMember{"watcher", "cy", 2.0}},
                                          PlanarPose{}, 0.0);
    ASSERT_NE(started.group, nullptr) << started.problem;
    ASSERT_EQ(started.group->Uncorrected().size(), 1U);
    EXPECT_NE(started.group->Uncorrected()[0].find("watcher"), std::string::npos);
    EXPECT_EQ(started.group->Residual("watcher"), 0.0F);
    EXPECT_EQ(started.group->Placement("watcher", 5.0), started.group->BasePlacement("watcher"));
}

TEST(PairGroupTest, SeveralLinksAreFittedTogetherAndTheLeftOverIsReported) {
    auto set = MakeSet();
    // Two links whose contacts cannot both meet: the follower's two hands are 0.4 m apart, the leader's 0.2 m.
    set->roles[0].contacts = {InteractionContact{"left", {-0.1F, 1.0F, 0.7F}}, InteractionContact{"right", {0.1F, 1.0F, 0.7F}}};
    set->roles[1].contacts = {InteractionContact{"left", {-0.2F, 1.0F, 0.7F}}, InteractionContact{"right", {0.2F, 1.0F, 0.7F}}};
    set->links = {ContactLink{"giver", "left", "taker", "left", 1.0F}, ContactLink{"giver", "right", "taker", "right", 1.0F}};
    const auto started = PairGroup::Start(set, Members(), PlanarPose{}, 0.0);
    ASSERT_NE(started.group, nullptr) << started.problem;
    EXPECT_NEAR(started.group->Residual("taker"), 0.1F, 1e-3F) << "each hand is 0.1 m off at best";
}

} // namespace
} // namespace AE::PoseDrive
