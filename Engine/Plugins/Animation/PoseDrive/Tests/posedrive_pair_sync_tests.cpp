// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_pair_sync.h"

#include <cmath>
#include <limits>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

std::shared_ptr<const PairGroup> MakeGroup(const double giver = 2.0, const double taker = 3.0) {
    auto set = std::make_shared<InteractionSet>();
    set->id = "handover";
    set->leader = "giver";
    set->roles = {InteractionRole{"giver", "give", PlanarPose{{0.0F, 0.0F, 0.6F}, 0.0F}, {}},
                  InteractionRole{"taker", "take", PlanarPose{{0.0F, 0.0F, 0.6F}, 0.0F}, {}}};
    const auto started = PairGroup::Start(set, {GroupMember{"giver", "ann", giver}, GroupMember{"taker", "bo", taker}}, PlanarPose{}, 10.0);
    return started.group;
}

const RoleDirective& Of(const SyncStep& step, const char* role) {
    for (const RoleDirective& directive : step.roles) {
        if (directive.role == role) {
            return directive;
        }
    }
    ADD_FAILURE() << "no directive for " << role;
    static const RoleDirective none;
    return none;
}

TEST(PairSyncTest, WithNoReportsEveryoneFollowsThePairsOwnClock) {
    PairSync sync(MakeGroup());
    const SyncStep step = sync.Step(11.0);
    EXPECT_EQ(step.state, PairState::Running);
    ASSERT_EQ(step.roles.size(), 2U);
    EXPECT_NEAR(Of(step, "giver").clipTime, 1.0, 1e-9);
    EXPECT_NEAR(Of(step, "taker").clipTime, 1.0, 1e-9);
    EXPECT_EQ(Of(step, "taker").rate, 1.0F);
    EXPECT_FALSE(Of(step, "taker").seek);
    EXPECT_EQ(Of(step, "taker").character, "bo");
}

TEST(PairSyncTest, TheLeadersClipIsTheClockAndAFollowerThatLagsIsHurried) {
    PairSync sync(MakeGroup());
    sync.ReportClipTime("giver", 1.0);
    sync.ReportClipTime("taker", 0.9);
    SyncStep step = sync.Step(11.0);
    EXPECT_NEAR(Of(step, "taker").clipTime, 1.0, 1e-9);
    EXPECT_GT(Of(step, "taker").rate, 1.0F) << "behind: faster";
    EXPECT_LE(Of(step, "taker").rate, 1.2F + 1e-6F);
    EXPECT_EQ(Of(step, "giver").rate, 1.0F) << "the leader is never hurried";
    // Ahead: slower, and never past the limit.
    sync.ReportClipTime("taker", 1.4);
    step = sync.Step(11.0);
    EXPECT_LT(Of(step, "taker").rate, 1.0F);
    EXPECT_GE(Of(step, "taker").rate, 0.8F - 1e-6F);
    // In step: as authored.
    sync.ReportClipTime("taker", 1.0);
    EXPECT_EQ(Of(sync.Step(11.0), "taker").rate, 1.0F);
}

TEST(PairSyncTest, TheLeaderSlowingDownCarriesTheFollowersWithIt) {
    PairSync sync(MakeGroup());
    sync.ReportClipTime("giver", 0.4); // stalled while the pair's own clock says 1.0
    sync.ReportClipTime("taker", 0.4);
    const SyncStep step = sync.Step(11.0);
    EXPECT_NEAR(Of(step, "taker").clipTime, 0.4, 1e-9);
    EXPECT_EQ(Of(step, "taker").rate, 1.0F);
}

TEST(PairSyncTest, ATooFarFollowerIsMovedNotHurried) {
    PairSync sync(MakeGroup());
    sync.ReportClipTime("giver", 1.5);
    sync.ReportClipTime("taker", 0.5);
    const SyncStep step = sync.Step(11.5);
    EXPECT_TRUE(Of(step, "taker").seek);
    EXPECT_NEAR(Of(step, "taker").clipTime, 1.5, 1e-9);
    EXPECT_EQ(Of(step, "taker").rate, 1.0F);
}

TEST(PairSyncTest, AShorterClipIsHeldAtItsEndWhileTheLongerOnePlays) {
    PairSync sync(MakeGroup(3.0, 2.0)); // the leader's clip is the longer one
    const SyncStep step = sync.Step(12.6);
    EXPECT_NEAR(Of(step, "giver").clipTime, 2.6, 1e-9);
    EXPECT_NEAR(Of(step, "taker").clipTime, 2.0, 1e-9) << "held at its own end";
}

TEST(PairSyncTest, WhenEveryClipHasPlayedItFinishesAndReleasesOnce) {
    PairSync sync(MakeGroup());
    EXPECT_EQ(sync.Step(12.9).state, PairState::Running);
    const SyncStep done = sync.Step(13.0);
    EXPECT_EQ(done.state, PairState::Finished);
    EXPECT_TRUE(done.reason.empty());
    ASSERT_EQ(done.roles.size(), 2U);
    EXPECT_TRUE(done.roles[0].release);
    EXPECT_EQ(done.roles[0].blend, 0.0F) << "the clips ended on their own";
    const SyncStep after = sync.Step(13.1);
    EXPECT_EQ(after.state, PairState::Finished);
    EXPECT_TRUE(after.roles.empty()) << "released once";
    EXPECT_EQ(sync.State(), PairState::Finished);
}

TEST(PairSyncTest, AnInterruptionEndsItAtOnceAndBlendsEveryoneOut) {
    PairSyncOptions options;
    options.exitBlend = 0.4F;
    PairSync sync(MakeGroup(), options);
    sync.ReportClipTime("giver", 0.5);
    sync.Interrupt("the giver was hit");
    sync.Interrupt("ignored: it has already ended");
    const SyncStep step = sync.Step(10.5);
    EXPECT_EQ(step.state, PairState::Interrupted);
    EXPECT_EQ(step.reason, "the giver was hit");
    ASSERT_EQ(step.roles.size(), 2U);
    for (const RoleDirective& directive : step.roles) {
        EXPECT_TRUE(directive.release);
        EXPECT_EQ(directive.blend, 0.4F);
    }
    EXPECT_NEAR(Of(step, "giver").clipTime, 0.5, 1e-9) << "where it was when it let go";
    EXPECT_TRUE(sync.Step(10.6).roles.empty());
}

TEST(PairSyncTest, ALostCharacterEndsThePair) {
    PairSync sync(MakeGroup());
    sync.ReportLost("nobody");
    EXPECT_EQ(sync.Step(10.5).state, PairState::Running) << "a role the group lacks is ignored";
    sync.ReportLost("taker");
    const SyncStep step = sync.Step(10.6);
    EXPECT_EQ(step.state, PairState::Interrupted);
    EXPECT_NE(step.reason.find("taker"), std::string::npos);
}

TEST(PairSyncTest, ACharacterPushedTooFarFromItsPlaceBreaksThePairOnlyWhenAsked) {
    PairSyncOptions options;
    options.breakDistance = 0.5F;
    const auto group = MakeGroup();
    PairSync sync(group, options);
    const PlanarPose place = group->Placement("taker", 10.5);
    sync.ReportPose("taker", PlanarPose{{place.position.x + 0.3F, place.position.y, place.position.z}, place.yaw});
    EXPECT_EQ(sync.Step(10.5).state, PairState::Running);
    sync.ReportPose("taker", PlanarPose{{place.position.x + 0.8F, place.position.y, place.position.z}, place.yaw});
    const SyncStep broken = sync.Step(10.5);
    EXPECT_EQ(broken.state, PairState::Interrupted);
    EXPECT_NE(broken.reason.find("taker"), std::string::npos);

    PairSync lenient(group);
    lenient.ReportPose("taker", PlanarPose{{place.position.x + 5.0F, place.position.y, place.position.z}, place.yaw});
    EXPECT_EQ(lenient.Step(10.5).state, PairState::Running) << "no break distance: never";
}

TEST(PairSyncTest, BadReportsAreIgnored) {
    PairSync sync(MakeGroup());
    sync.ReportClipTime("giver", std::numeric_limits<double>::quiet_NaN());
    sync.ReportClipTime("nobody", 5.0);
    sync.ReportPose("taker", PlanarPose{{std::numeric_limits<float>::quiet_NaN(), 0, 0}, 0.0F});
    const SyncStep step = sync.Step(11.0);
    EXPECT_NEAR(Of(step, "giver").clipTime, 1.0, 1e-9) << "still the pair's own clock";
}

} // namespace
} // namespace AE::PoseDrive
