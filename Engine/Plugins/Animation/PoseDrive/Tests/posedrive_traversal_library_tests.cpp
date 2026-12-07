// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_traversal_library.h"

#include "posedrive_database_builder.h"
#include "posedrive_mirror_table.h"
#include "posedrive_test_clip.h"

#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

using Testing::PlainClip;

#define SKIP_WITHOUT_RUST()                                  \
    if (!Native::IsAvailable()) {                            \
        GTEST_SKIP() << "the Rust core is not in this build"; \
    }

std::shared_ptr<PlainClip> MakeClip(const std::string& id, const float speed) {
    auto clip = std::make_shared<PlainClip>();
    clip->clipId = id;
    clip->durationSeconds = 3.0;
    clip->conformed = true;
    clip->rest = {Testing::RestBone{"Hips", -1, {0.0F, 1.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}},
                  Testing::RestBone{"LeftFoot", 0, {0.2F, -0.9F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}},
                  Testing::RestBone{"RightFoot", 0, {-0.2F, -0.9F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}};
    const LocalTransform start{{0.0F, 1.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}};
    const LocalTransform end{{0.0F, 1.0F, 3.0F * speed}, {}, {1.0F, 1.0F, 1.0F}};
    clip->bones = {Testing::Track{"Hips", {{0.0, start}, {3.0, end}}}};
    return clip;
}

PoseSchema Schema() {
    PoseSchema schema;
    schema.id = "traversal-test";
    schema.rootJoint = "Hips";
    schema.sampleRate = 30.0F;
    schema.tags = {"hop", "vault", "mantle"};
    FeatureChannel velocity;
    velocity.id = "velocity";
    velocity.kind = ChannelKind::RootVelocity;
    schema.channels = {velocity};
    return schema;
}

TraversalRules Rules() {
    TraversalCondition low;
    low.name = "obstacle.height";
    low.hasMin = low.hasMax = true;
    low.min = 0.1;
    low.max = 0.5;
    TraversalCondition mid = low;
    mid.min = 0.5;
    mid.max = 1.4;
    TraversalCondition high = low;
    high.min = 1.0;
    high.max = 2.5;
    TraversalRules set;
    set.id = "parkour";
    set.rules = {TraversalRule{"hop", {low}, {"hop"}}, TraversalRule{"vault", {mid}, {"vault"}}, TraversalRule{"mantle", {high}, {"mantle"}}};
    return set;
}

struct Built final {
    std::shared_ptr<PlainClip> hop = MakeClip("hop-a", 0.5F);
    std::shared_ptr<PlainClip> vaultOk = MakeClip("vault-a", 1.0F);
    std::shared_ptr<PlainClip> vaultTooHigh = MakeClip("vault-b", 1.5F);
    PoseDatabaseLibrary library;
    std::shared_ptr<const LibraryEntry> entry;

    bool Make() {
        const std::vector<BuildClip> clips{BuildClip{hop.get(), false, 1U, {}, true, {}}, BuildClip{vaultOk.get(), false, 2U, {}, false, {}},
                                           BuildClip{vaultTooHigh.get(), false, 2U, {}, false, {}}};
        BuildOptions options;
        options.index = IndexChoice::Linear;
        auto database = std::make_shared<PoseDatabase>();
        MirrorTable table;
        table.pairs = {{"LeftFoot", "RightFoot"}};
        options.mirror = &table;
        if (!BuildPoseDatabase(Schema(), clips, options, *database).IsOk()) {
            return false;
        }
        const std::vector<LibraryClip> bindings{{"hop-a", 1U, {}}, {"vault-a", 2U, {"obstacle.height=0.6..1.2"}}, {"vault-b", 3U, {"obstacle.height=2..3"}}};
        if (!library.Add("moves", database, bindings).IsOk()) {
            return false;
        }
        entry = library.Find("moves");
        return entry != nullptr;
    }
};

TEST(PoseDriveTraversalLibrary, AClipServesTheRulesItsPosesAreTaggedForAndNothingElse) {
    SKIP_WITHOUT_RUST();
    Built built;
    ASSERT_TRUE(built.Make());
    const TraversalCoverage coverage = CoverTraversal(Rules(), *built.entry);
    ASSERT_EQ(coverage.rules.size(), 3U);
    const std::vector<DatabaseClip>& clips = built.entry->database->Clips();
    ASSERT_GE(clips.size(), 4U) << "the hop and its mirrored copy, and two vaults";

    const auto serving = [&](const std::size_t rule) {
        std::vector<std::string> ids;
        for (std::size_t clip = 0U; clip < clips.size(); ++clip) {
            if (coverage.rules[rule].serving[clip] != 0U) {
                ids.push_back(clips[clip].id + (clips[clip].mirrored ? "+m" : ""));
            }
        }
        return ids;
    };
    EXPECT_EQ(serving(0), std::vector<std::string>{"hop-a"}) << "the mirrored copy cannot be played yet";
    EXPECT_EQ(serving(1), std::vector<std::string>{"vault-a"}) << "vault-b needs a height the rule never allows";
    EXPECT_TRUE(serving(2).empty());
    EXPECT_EQ(coverage.rules[0].servingCount, 1U);
    EXPECT_EQ(coverage.rules[1].conflicting.size(), 1U);
}

TEST(PoseDriveTraversalLibrary, WhatAnAuthorShouldLookAtIsSaidInWords) {
    SKIP_WITHOUT_RUST();
    Built built;
    ASSERT_TRUE(built.Make());
    const TraversalCoverage coverage = CoverTraversal(Rules(), *built.entry);
    ASSERT_EQ(coverage.unserved.size(), 1U);
    EXPECT_EQ(coverage.unserved[0], 2U);
    bool unserved = false;
    bool conflict = false;
    for (const std::string& line : coverage.problems) {
        unserved = unserved || line.find("rule \"mantle\": no clip can serve it") != std::string::npos;
        conflict = conflict || (line.find("\"vault-b\"") != std::string::npos && line.find("obstacle.height") != std::string::npos);
    }
    EXPECT_TRUE(unserved);
    EXPECT_TRUE(conflict);
}

TEST(PoseDriveTraversalLibrary, ATagTheDatabaseDoesNotHaveIsReportedEvenWhenAnotherTagServes) {
    SKIP_WITHOUT_RUST();
    Built built;
    ASSERT_TRUE(built.Make());
    TraversalRules rules = Rules();
    rules.rules[0].tags = {"hop", "leap"};
    const TraversalCoverage coverage = CoverTraversal(rules, *built.entry);
    bool leap = false;
    for (const std::string& line : coverage.problems) {
        leap = leap || line.find("\"leap\"") != std::string::npos;
    }
    EXPECT_TRUE(leap);
    EXPECT_EQ(coverage.rules[0].servingCount, 1U);
}

TEST(PoseDriveTraversalLibrary, TheAllowedListForTheSearchIsTheUnionOfTheRulesThatFit) {
    SKIP_WITHOUT_RUST();
    Built built;
    ASSERT_TRUE(built.Make());
    const TraversalCoverage coverage = CoverTraversal(Rules(), *built.entry);
    const std::size_t count = built.entry->database->Clips().size();
    const std::vector<std::uint8_t> none = coverage.ServingAny({}, count);
    EXPECT_EQ(none.size(), count);
    for (const std::uint8_t value : none) {
        EXPECT_EQ(value, 0U);
    }
    const std::vector<std::uint8_t> both = coverage.ServingAny({0U, 1U, 99U}, count);   // an index past the rules is ignored
    std::size_t allowed = 0U;
    for (const std::uint8_t value : both) {
        allowed += value;
    }
    EXPECT_EQ(allowed, 2U);
}

TEST(PoseDriveTraversalLibrary, ARequirementOnAnotherNumberNeverContradictsARule) {
    SKIP_WITHOUT_RUST();
    Built built;
    ASSERT_TRUE(built.Make());
    PoseDatabaseLibrary other;
    const std::vector<LibraryClip> bindings{{"hop-a", 1U, {"env.wallDistance=0..0.5"}}, {"vault-a", 2U, {}}, {"vault-b", 3U, {}}};
    ASSERT_TRUE(other.Add("moves", built.entry->database, bindings).IsOk());
    const TraversalCoverage coverage = CoverTraversal(Rules(), *other.Find("moves"));
    EXPECT_EQ(coverage.rules[0].servingCount, 1U);
    EXPECT_EQ(coverage.rules[1].servingCount, 2U) << "without the requirement both vault clips serve";
}

TEST(PoseDriveTraversalLibrary, NoDatabaseIsSaid) {
    LibraryEntry empty;
    const TraversalCoverage coverage = CoverTraversal(Rules(), empty);
    ASSERT_EQ(coverage.problems.size(), 1U);
    EXPECT_EQ(coverage.problems[0], "no database");
}

TEST(PoseDriveTraversalLibrary, SetsAreKeptByIdAndAnInvalidSetIsRefused) {
    TraversalLibrary library;
    EXPECT_EQ(library.Count(), 0U);
    EXPECT_EQ(library.Set(Rules()), "");
    EXPECT_EQ(library.Count(), 1U);
    const auto first = library.Find("parkour");
    ASSERT_NE(first, nullptr);
    TraversalRules changed = Rules();
    changed.rules.pop_back();
    EXPECT_EQ(library.Set(changed), "");
    EXPECT_EQ(library.Count(), 1U);
    EXPECT_EQ(library.Find("parkour")->rules.size(), 2U);
    EXPECT_EQ(first->rules.size(), 3U) << "a node that kept the old set is not disturbed";
    TraversalRules bad = Rules();
    bad.rules[0].conditions.clear();
    EXPECT_NE(library.Set(bad), "");
    EXPECT_EQ(library.Find("parkour")->rules.size(), 2U) << "a refused set changes nothing";
    EXPECT_TRUE(library.Remove("parkour"));
    EXPECT_FALSE(library.Remove("parkour"));
    EXPECT_EQ(library.Find("parkour"), nullptr);
}

TEST(PoseDriveTraversalLibrary, SetsCanBeChangedFromManyThreads) {
    TraversalLibrary library;
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&library, t] {
            for (int i = 0; i < 200; ++i) {
                TraversalRules rules = Rules();
                rules.id = "set" + std::to_string((t + i) % 5);
                (void)library.Set(rules);
                (void)library.Find(rules.id);
                if (i % 7 == 0) {
                    library.Remove(rules.id);
                }
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    EXPECT_LE(library.Count(), 5U);
}

} // namespace
} // namespace AE::PoseDrive
