// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_interaction_hub.h"

#include <string>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

TraversalCondition Range(const std::string& name, const double min, const double max) {
    TraversalCondition condition;
    condition.name = name;
    condition.hasMin = condition.hasMax = true;
    condition.min = min;
    condition.max = max;
    return condition;
}

std::shared_ptr<InteractionLibrary> MakeLibrary() {
    auto library = std::make_shared<InteractionLibrary>();
    InteractionSet handover;
    handover.id = "handover";
    handover.leader = "giver";
    handover.roles = {InteractionRole{"giver", "give", PlanarPose{{0.0F, 0.0F, 0.6F}, 0.0F}, {}},
                      InteractionRole{"taker", "take", PlanarPose{{0.0F, 0.0F, 0.6F}, 0.0F}, {}}};
    handover.start = {Range("partner.distance", 0.5, 3.0), Range("partner.bearing", -0.6, 0.6)};
    EXPECT_EQ(library->Set(handover), "");
    return library;
}

bool Durations(const std::string& clip, double& seconds) {
    if (clip == "give") {
        seconds = 2.0;
        return true;
    }
    if (clip == "take") {
        seconds = 3.0;
        return true;
    }
    return false;
}

PlanarPose At(const float x, const float z, const float yaw = 0.0F) {
    return PlanarPose{{x, 0.0F, z}, yaw};
}

TEST(InteractionHubTest, ARequestFindsTheNearestFittingPartnerAndStartsThePair) {
    InteractionHub hub(MakeLibrary(), Durations);
    hub.SetCharacter("ann", At(0, 0));
    hub.SetCharacter("bo", At(0, 2.0F));   // ahead, in reach
    hub.SetCharacter("cy", At(0, 1.0F));   // ahead and nearer
    hub.SetCharacter("di", At(3.0F, 0));   // on the right: bearing 90 degrees, does not fit
    const HubStart start = hub.Request("ann", 0.0);
    ASSERT_TRUE(start.Started()) << start.problem;
    ASSERT_NE(start.group, nullptr);
    // The nearest has the smaller margin here (1 m is 0.5 m from the limit, 2 m is 1 m from either), so "bo" wins.
    EXPECT_EQ(start.group->MemberOfRole("giver")->character, "ann");
    EXPECT_EQ(start.group->MemberOfRole("taker")->character, "bo");
    EXPECT_EQ(start.group->MemberOfRole("giver")->duration, 2.0);
    EXPECT_EQ(hub.PairOf("ann"), start.pairId);
    EXPECT_EQ(hub.PairOf("bo"), start.pairId);
    EXPECT_EQ(hub.PairOf("cy"), "");
    EXPECT_EQ(hub.PairCount(), 1U);
    EXPECT_NEAR(start.group->WorldAnchor().position.z, 1.0F, 1e-5F) << "between the two";
}

TEST(InteractionHubTest, WhoIsBusyOrOutOfReachOrDoesNotFitIsNotAPartner) {
    InteractionHub hub(MakeLibrary(), Durations);
    hub.SetCharacter("ann", At(0, 0));
    hub.SetCharacter("far", At(0, 9.0F));
    EXPECT_EQ(hub.Request("ann", 0.0).problem, "no free character in reach fits a set");
    EXPECT_NE(hub.Request("ghost", 0.0).problem.find("not known"), std::string::npos);
    hub.SetCharacter("bo", At(0, 2.0F));
    ASSERT_TRUE(hub.Request("ann", 0.0).Started());
    hub.SetCharacter("cy", At(0, 1.5F));
    EXPECT_NE(hub.Request("cy", 0.0).problem.find("no free character"), std::string::npos) << "ann and bo are busy";
    EXPECT_NE(hub.Request("ann", 0.1).problem.find("already in a pair"), std::string::npos);
}

TEST(InteractionHubTest, AClipTheHostDoesNotKnowStopsThatSetAndIsSaid) {
    InteractionHub hub(MakeLibrary(), [](const std::string&, double&) { return false; });
    hub.SetCharacter("ann", At(0, 0));
    hub.SetCharacter("bo", At(0, 2.0F));
    const HubStart start = hub.Request("ann", 0.0);
    EXPECT_FALSE(start.Started());
    EXPECT_EQ(start.problem, "every set that fits was refused");
    ASSERT_EQ(start.notes.size(), 1U);
    EXPECT_NE(start.notes[0].find("not known"), std::string::npos);
    EXPECT_EQ(hub.PairCount(), 0U);
}

TEST(InteractionHubTest, GraphNumbersComeFromTheCharacterThatAsks) {
    auto library = MakeLibrary();
    InteractionSet careful = *library->Find("handover");
    careful.id = "careful";
    careful.start = {Range("calm", 0.5, 1.0)};
    ASSERT_EQ(library->Set(careful), "");
    ASSERT_EQ(library->Set([&] {
        InteractionSet other = *library->Find("handover");
        other.id = "handover";
        other.start = {Range("partner.distance", 5.0, 6.0)};
        return other;
    }()), "");
    InteractionHub hub(library, Durations);
    hub.SetCharacter("ann", At(0, 0));
    hub.SetCharacter("bo", At(0, 2.0F));
    EXPECT_FALSE(hub.Request("ann", 0.0).Started()) << "no number given: the set needing 'calm' does not fit";
    const auto numbers = [](const std::string& character, const std::string& name, double& value) {
        value = 0.8;
        return character == "ann" && name == "calm";
    };
    const HubStart start = hub.Request("ann", 0.0, numbers);
    ASSERT_TRUE(start.Started()) << start.problem;
    EXPECT_EQ(start.group->Set().id, "careful");
}

TEST(InteractionHubTest, BeginStartsAChosenSetWhateverItsConditionsSay) {
    InteractionHub hub(MakeLibrary(), Durations);
    hub.SetCharacter("ann", At(0, 0));
    hub.SetCharacter("bo", At(8.0F, 0));
    EXPECT_NE(hub.Begin("nothing", "ann", "bo", 0.0).problem.find("not in the project"), std::string::npos);
    EXPECT_NE(hub.Begin("handover", "ann", "ann", 0.0).problem.find("own partner"), std::string::npos);
    EXPECT_NE(hub.Begin("handover", "ann", "zed", 0.0).problem.find("not known"), std::string::npos);
    const HubStart start = hub.Begin("handover", "bo", "ann", 0.0);
    ASSERT_TRUE(start.Started()) << start.problem;
    EXPECT_EQ(start.group->MemberOfRole("giver")->character, "bo") << "the leader plays the leader's role";
    EXPECT_NE(hub.Begin("handover", "bo", "ann", 0.0).problem.find("not free"), std::string::npos);
}

TEST(InteractionHubTest, AFrameGivesDirectivesAndAFinishedPairFreesBothAfterACooldown) {
    HubOptions options;
    options.cooldownSeconds = 2.0;
    InteractionHub hub(MakeLibrary(), Durations, options);
    hub.SetCharacter("ann", At(0, 0));
    hub.SetCharacter("bo", At(0, 2.0F));
    ASSERT_TRUE(hub.Request("ann", 10.0).Started());
    hub.ReportClipTime("ann", 1.0);
    std::vector<PairFrame> frames = hub.Update(11.0);
    ASSERT_EQ(frames.size(), 1U);
    EXPECT_EQ(frames[0].state, PairState::Running);
    ASSERT_EQ(frames[0].roles.size(), 2U);
    EXPECT_EQ(frames[0].roles[0].character, "ann");
    EXPECT_NEAR(frames[0].roles[1].clipTime, 1.0, 1e-9) << "bo follows ann's clip";
    frames = hub.Update(13.0);
    ASSERT_EQ(frames.size(), 1U);
    EXPECT_EQ(frames[0].state, PairState::Finished);
    EXPECT_TRUE(frames[0].roles[0].release);
    EXPECT_EQ(hub.PairCount(), 0U);
    EXPECT_EQ(hub.PairOf("ann"), "");
    EXPECT_NE(hub.Request("ann", 14.0).problem.find("resting"), std::string::npos) << "the cooldown runs to 15";
    EXPECT_TRUE(hub.Request("ann", 15.0).Started());
    EXPECT_TRUE(hub.Update(15.0).front().roles.size() == 2U);
}

TEST(InteractionHubTest, CancelAndRemovingACharacterEndThePairAtTheNextFrame) {
    InteractionHub hub(MakeLibrary(), Durations);
    hub.SetCharacter("ann", At(0, 0));
    hub.SetCharacter("bo", At(0, 2.0F));
    ASSERT_TRUE(hub.Request("ann", 0.0).Started());
    hub.Cancel("bo", "bo was hit");
    std::vector<PairFrame> frames = hub.Update(0.5);
    ASSERT_EQ(frames.size(), 1U);
    EXPECT_EQ(frames[0].state, PairState::Interrupted);
    EXPECT_EQ(frames[0].reason, "bo was hit");
    EXPECT_TRUE(hub.Update(0.6).empty());

    InteractionHub other(MakeLibrary(), Durations);
    other.SetCharacter("ann", At(0, 0));
    other.SetCharacter("bo", At(0, 2.0F));
    ASSERT_TRUE(other.Request("ann", 0.0).Started());
    other.RemoveCharacter("bo");
    EXPECT_FALSE(other.HasCharacter("bo"));
    frames = other.Update(0.5);
    ASSERT_EQ(frames.size(), 1U);
    EXPECT_EQ(frames[0].state, PairState::Interrupted);
    EXPECT_NE(frames[0].reason.find("taker"), std::string::npos);
    EXPECT_TRUE(other.HasCharacter("ann"));
    EXPECT_EQ(other.PairOf("ann"), "");
    EXPECT_FALSE(other.Request("ann", 100.0).Started()) << "bo is gone, nobody to pair with";
}

TEST(InteractionHubTest, AMovedCharacterIsReportedToItsPairSoItCanBreak) {
    HubOptions options;
    options.sync.breakDistance = 0.5F;
    InteractionHub hub(MakeLibrary(), Durations, options);
    hub.SetCharacter("ann", At(0, 0));
    hub.SetCharacter("bo", At(0, 2.0F));
    const HubStart start = hub.Request("ann", 0.0);
    ASSERT_TRUE(start.Started());
    const PlanarPose place = start.group->Placement("taker", 0.2);
    hub.SetCharacter("bo", PlanarPose{{place.position.x + 2.0F, place.position.y, place.position.z}, place.yaw});
    const std::vector<PairFrame> frames = hub.Update(0.2);
    ASSERT_EQ(frames.size(), 1U);
    EXPECT_EQ(frames[0].state, PairState::Interrupted);
}

} // namespace
} // namespace AE::PoseDrive
