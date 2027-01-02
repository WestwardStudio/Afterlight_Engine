// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "../Modules/Library/Internal/posedrive_clip_checks.h"
#include "../Modules/Library/Internal/posedrive_clip_filter.h"

#include <array>
#include <gtest/gtest.h>

namespace AE::PoseDrive::Tests {
namespace {

TEST(PoseDriveClipFilter, NamedAndAuthoredQueriesDoNotWaitForClipInspection) {
    DocumentClip pending;
    pending.name = "Walk_123 Forward";
    pending.tags = {"walk", "forward"};
    pending.requirements = {"motion.speed=0..1"};
    pending.metadataPending = true;

    auto ready = pending;
    ready.metadataPending = false;
    ready.metadataValid = true;
    ready.hasBones = true;
    ready.hasRest = true;
    ready.durationSeconds = 2.5;
    ready.restBoneCount = 65;

    for (const std::string query : {"Walk_123", "Walk Forward", "walk_123 forward", "tag:walk tag:forward",
                                    "needs:motion.speed tag:walk", "walk_123 nope", "req:motion.speed=0..1"}) {
        EXPECT_FALSE(ClipFilterNeedsMetadata(query)) << query;
        EXPECT_EQ(MatchesClipFilter(pending, query), MatchesClipFilter(ready, query)) << query;
    }
    EXPECT_TRUE(MatchesClipFilter(pending, "Walk_123"));
    EXPECT_TRUE(MatchesClipFilter(pending, "Walk Forward"));

    for (const std::string query : {"type:skeletal", "duration>=1", "status:ready", "missing:false", "conformed:false",
                                    "bones=65", "2.5", "walk type:skeletal", "events>0", "restbones", "skeletal"}) {
        EXPECT_TRUE(ClipFilterNeedsMetadata(query)) << query;
    }
    EXPECT_TRUE(MatchesClipFilter(ready, "duration>=1"));
    EXPECT_FALSE(MatchesClipFilter(pending, "duration>=1"));
    EXPECT_TRUE(MatchesClipFilter(ready, "type:skeletal"));
    EXPECT_FALSE(MatchesClipFilter(pending, "type:skeletal"));
    EXPECT_TRUE(MatchesClipFilter(ready, "walk type:skeletal"));
    EXPECT_FALSE(MatchesClipFilter(pending, "walk type:skeletal"));
}

TEST(PoseDriveClipFilter, EveryMetadataSubstringThatChangesPredicateStillRequestsInspection) {
    DocumentClip pending;
    pending.name = "Neutral_Walk_123";
    pending.tags = {"walk"};
    pending.requirements = {"motion.phase=4"};
    pending.metadataPending = true;
    auto ready = pending;
    ready.metadataPending = false;
    ready.metadataValid = true;
    ready.hasBones = ready.hasRest = ready.conformed = true;
    ready.objectSampleCount = ready.morphTrackCount = ready.eventCount = 1;
    ready.boneTrackCount = 124;
    ready.restBoneCount = 256;
    for (double duration : {0.0, 1.0, 2.34567, 1.0e-9, 1.0e20}) {
        ready.durationSeconds = duration;
        // Exact substrings of every word and numeric emission used by the
        // production predicate. No query cleared by the classifier may
        // change its result after these clip summaries arrive.
        const std::vector<std::string> words{
            "missing", "skeletal", "bones", "rest", "skeleton", "conformed", "retargeted",
            "object", "transform", "facial", "morph", "blendshape", "events", "markers",
            "restbones", "124", "256", FilterFloat(static_cast<float>(duration))
        };
        for (const auto& word : words) {
            for (std::size_t i = 0; i < word.size(); ++i) {
                for (std::size_t len = 1; len <= word.size() - i; ++len) {
                    const std::string token = word.substr(i, len);
                    for (const std::string query : {token, "walk " + token, "tag:walk " + token}) {
                        if (MatchesClipFilter(pending, query) != MatchesClipFilter(ready, query)) {
                            EXPECT_TRUE(ClipFilterNeedsMetadata(query)) << query;
                        }
                    }
                }
            }
        }
    }
    auto missing = pending;
    missing.metadataPending = false;
    missing.missing = true;
    EXPECT_TRUE(MatchesClipFilter(missing, "missing"));
    EXPECT_FALSE(MatchesClipFilter(pending, "missing"));
    EXPECT_TRUE(ClipFilterNeedsMetadata("missing"));
}

TEST(PoseDriveClipChecks, SelectAllUsesOnlyVisibleIdsAndDoesNotCarryPriorChecks) {
    ClipChecks checks;
    const std::array<std::uint64_t, 2> visible{42, 17};
    EXPECT_FALSE(checks.IsActive());
    EXPECT_FALSE(checks.All({}));
    checks.Toggle(99);
    checks.SetVisible(visible, true);
    EXPECT_TRUE(checks.IsActive());
    EXPECT_TRUE(checks.All(visible));
    EXPECT_FALSE(checks.Contains(99));
    checks.Toggle(17);
    EXPECT_TRUE(checks.Contains(42));
    EXPECT_FALSE(checks.Contains(17));
    EXPECT_FALSE(checks.All(visible));
}

TEST(PoseDriveClipChecks, FilteringKeepsOnlyVisibleChecksAndNeverRechecksAHiddenClip) {
    ClipChecks checks;
    const std::array<std::uint64_t, 3> initial{8, 13, 21};
    const std::array<std::uint64_t, 1> filtered{13};
    checks.SetVisible(initial, true);
    checks.RetainVisible(filtered);
    EXPECT_TRUE(checks.All(filtered));
    checks.RetainVisible(initial);
    EXPECT_FALSE(checks.Contains(8));
    EXPECT_FALSE(checks.Contains(21));
    EXPECT_TRUE(checks.Contains(13));
}

TEST(PoseDriveClipChecks, UncheckingDoesNotFallThroughToFocusUntilTheUserPicksARow) {
    ClipChecks checks;
    const std::array<std::uint64_t, 1> visible{21};
    checks.Toggle(21);
    checks.UseFocusIfEmpty();
    EXPECT_TRUE(checks.IsActive());
    checks.Toggle(21);
    EXPECT_TRUE(checks.IsActive());
    EXPECT_FALSE(checks.Contains(21));
    checks.UseFocusIfEmpty();
    EXPECT_FALSE(checks.IsActive());
    checks.SetVisible(visible, true);
    checks.SetVisible(visible, false);
    EXPECT_TRUE(checks.IsActive());
    EXPECT_FALSE(checks.All(visible));
}

} // namespace
} // namespace AE::PoseDrive::Tests
