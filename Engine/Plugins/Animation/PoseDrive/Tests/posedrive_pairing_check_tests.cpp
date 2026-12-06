// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_pairing_check.h"

#include "posedrive_test_clip.h"

#include <map>
#include <memory>
#include <string>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

using Testing::Key;
using Testing::PlainClip;
using Testing::RestBone;
using Testing::Track;

/// A root with a hand that moves from `from` to `to` over `duration` seconds.
std::shared_ptr<PlainClip> HandClip(const std::string& id, const double duration, const Math::Vector3& from, const Math::Vector3& to) {
    auto clip = std::make_shared<PlainClip>();
    clip->clipId = id;
    clip->durationSeconds = duration;
    clip->rest = {RestBone{"root", -1, {}, {}, {1.0F, 1.0F, 1.0F}}, RestBone{"hand", 0, from, {}, {1.0F, 1.0F, 1.0F}}};
    LocalTransform start;
    start.position = from;
    LocalTransform end;
    end.position = to;
    clip->bones = {Track{"hand", {Key{0.0, start}, Key{duration, end}}}};
    return clip;
}

InteractionSet MakeSet() {
    InteractionSet set;
    set.id = "greeting";
    set.leader = "giver";
    set.roles = {InteractionRole{"giver", "give-a", PlanarPose{{0.0F, 0.0F, 0.6F}, 0.0F}, {InteractionContact{"hand", {0.3F, 1.1F, 0.7F}}}},
                 InteractionRole{"taker", "take-a", PlanarPose{{0.0F, 0.0F, 0.6F}, 3.14159F}, {InteractionContact{"hand", {-0.3F, 1.1F, 0.7F}}}}};
    set.links = {ContactLink{"giver", "hand", "taker", "hand", 2.0F}};
    return set;
}

struct Clips final {
    std::map<std::string, std::shared_ptr<PlainClip>> byId;
    [[nodiscard]] PairingClipFn Fn() const {
        return [this](const std::string& id) -> const PoseClip* {
            const auto found = byId.find(id);
            return found == byId.end() ? nullptr : found->second.get();
        };
    }
};

Clips Good() {
    Clips clips;
    clips.byId["give-a"] = HandClip("give-a", 2.0, {0.0F, 1.0F, 0.2F}, {0.3F, 1.1F, 0.7F});
    clips.byId["take-a"] = HandClip("take-a", 2.0, {0.0F, 1.0F, 0.2F}, {-0.3F, 1.1F, 0.7F});
    return clips;
}

TEST(PairingCheckTest, ASoundPairHasNoProblems) {
    const Clips clips = Good();
    const auto problems = CheckPairing(MakeSet(), clips.Fn());
    for (const PairingProblem& problem : problems) {
        ADD_FAILURE() << problem.text;
    }
    EXPECT_TRUE(problems.empty());
}

TEST(PairingCheckTest, ReportsMissingAndStaticClips) {
    Clips clips = Good();
    clips.byId.erase("take-a");
    auto problems = CheckPairing(MakeSet(), clips.Fn());
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_EQ(problems[0].kind, PairingProblem::Kind::Clip);
    EXPECT_EQ(problems[0].role, "taker");
    EXPECT_NE(problems[0].text.find("take-a"), std::string::npos);

    clips.byId["take-a"] = std::make_shared<PlainClip>();
    clips.byId["take-a"]->clipId = "take-a";
    clips.byId["take-a"]->durationSeconds = 2.0;
    problems = CheckPairing(MakeSet(), clips.Fn());
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_NE(problems[0].text.find("skeleton"), std::string::npos);
    EXPECT_TRUE(CheckPairing(MakeSet(), nullptr).size() == 2U);
}

TEST(PairingCheckTest, DurationsMustMatchTheLeadersWithinTheTolerance) {
    Clips clips = Good();
    clips.byId["take-a"] = HandClip("take-a", 2.05, {0.0F, 1.0F, 0.2F}, {-0.3F, 1.1F, 0.7F});
    EXPECT_TRUE(CheckPairing(MakeSet(), clips.Fn()).empty());
    clips.byId["take-a"] = HandClip("take-a", 3.0, {0.0F, 1.0F, 0.2F}, {-0.3F, 1.1F, 0.7F});
    const auto problems = CheckPairing(MakeSet(), clips.Fn());
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_EQ(problems[0].kind, PairingProblem::Kind::Duration);
    EXPECT_EQ(problems[0].role, "taker");
    PairingOptions loose;
    loose.durationTolerance = 1.5;
    EXPECT_TRUE(CheckPairing(MakeSet(), clips.Fn(), loose).empty());
}

TEST(PairingCheckTest, AContactMustLieNearTheSkeletonAtSomeMoment) {
    Clips clips = Good();
    InteractionSet set = MakeSet();
    // On the hand at the end of the clip, not at the start: sampled over the clip, so it is on the character.
    set.roles[0].contacts[0].position = {0.3F, 1.1F, 0.7F};
    EXPECT_TRUE(CheckPairing(set, clips.Fn()).empty());
    // A metre away from every bone at every moment.
    set.roles[0].contacts[0].position = {2.0F, 1.1F, 0.7F};
    const auto problems = CheckPairing(set, clips.Fn());
    bool contact = false;
    for (const PairingProblem& problem : problems) {
        contact = contact || (problem.kind == PairingProblem::Kind::Contact && problem.role == "giver");
    }
    EXPECT_TRUE(contact);
}

TEST(PairingCheckTest, LinkedContactsMustBeAbleToMeetWhenTheAnchorsCoincide) {
    const Clips clips = Good();
    InteractionSet set = MakeSet();
    // The taker's contact moved far from where the giver's is, though both clips stay valid.
    set.roles[1].contacts[0].position = {-0.3F, 1.1F, 2.0F};
    PairingOptions options;
    options.contactReach = 5.0F;
    const auto problems = CheckPairing(set, clips.Fn(), options);
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_EQ(problems[0].kind, PairingProblem::Kind::Link);
    EXPECT_NE(problems[0].text.find("giver.hand"), std::string::npos);
    options.linkGap = 3.0F;
    EXPECT_TRUE(CheckPairing(set, clips.Fn(), options).empty());
}

} // namespace
} // namespace AE::PoseDrive
