// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_traversal_document.h"

#include "posedrive_database_builder.h"
#include "posedrive_mirror_table.h"
#include "posedrive_test_clip.h"

#include <map>
#include <memory>
#include <string>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

using Testing::PlainClip;

#define SKIP_WITHOUT_RUST()                                  \
    if (!Native::IsAvailable()) {                            \
        GTEST_SKIP() << "the Rust core is not in this build"; \
    }

struct MemoryFiles final {
    std::map<std::string, std::string> files;
    DocumentIo Io() {
        DocumentIo io;
        io.read = [this](const std::string& path, std::uint32_t kind) -> std::optional<std::string> {
            const auto found = files.find(path);
            if (found == files.end() || kind != kPoseTraversalKind) {
                return std::nullopt;
            }
            return found->second;
        };
        io.write = [this](const std::string& path, std::uint32_t kind, const std::string& payload) {
            if (kind != kPoseTraversalKind) {
                return false;
            }
            files[path] = payload;
            return true;
        };
        return io;
    }
};

TraversalCondition Range(const std::string& name, const double min, const double max) {
    TraversalCondition condition;
    condition.name = name;
    condition.hasMin = condition.hasMax = true;
    condition.min = min;
    condition.max = max;
    return condition;
}

TraversalNumberFn Numbers(std::map<std::string, double> values) {
    return [values = std::move(values)](const std::string& name, double& out) {
        const auto found = values.find(name);
        if (found == values.end()) {
            return false;
        }
        out = found->second;
        return true;
    };
}

class TraversalDocumentTest : public ::testing::Test {
protected:
    TraversalDocumentTest() : doc(files.Io()) {}
    void SetUp() override {
        ASSERT_TRUE(CreateStarterTraversalRules(files.Io(), "Characters/course.aetraversal"));
        ASSERT_TRUE(doc.Open("Characters/course.aetraversal").IsOk());
    }
    /// Adds a second rule ("vault": 0.8 to 1.6, tag "vault").
    void AddVault() {
        ASSERT_EQ(doc.AddRule(0, "vault", Range("obstacle.height", 0.8, 1.6), "vault"), "");
    }
    MemoryFiles files;
    TraversalDocument doc;
};

TEST_F(TraversalDocumentTest, TheStarterIsOneValidRuleAndTakesItsIdFromTheFile) {
    EXPECT_EQ(doc.Rules().id, "course");
    ASSERT_EQ(doc.Rules().rules.size(), 1U);
    EXPECT_EQ(ValidateTraversalRules(doc.Rules()), "");
    EXPECT_FALSE(doc.IsDirty());
    EXPECT_FALSE(doc.CanUndo());
    TraversalDocument other(files.Io());
    EXPECT_FALSE(other.Open("missing.aetraversal").IsOk());
    files.files["bad.aetraversal"] = "{ not json";
    EXPECT_FALSE(other.Open("bad.aetraversal").IsOk());
    EXPECT_EQ(other.AddRule(-1, "x", Range("obstacle.height", 0.0, 1.0), "t"), "There is no traversal rule set open.");
}

TEST_F(TraversalDocumentTest, EveryEditIsOneUndoStepAndSavingKeepsIt) {
    AddVault();
    EXPECT_TRUE(doc.IsDirty());
    ASSERT_EQ(doc.Rules().rules.size(), 2U);
    EXPECT_EQ(doc.Rules().rules[1].id, "vault");
    EXPECT_TRUE(doc.Undo());
    EXPECT_EQ(doc.Rules().rules.size(), 1U);
    EXPECT_FALSE(doc.IsDirty()) << "back to what was saved";
    EXPECT_TRUE(doc.Redo());
    EXPECT_EQ(doc.Rules().rules.size(), 2U);
    ASSERT_TRUE(doc.Save().IsOk());
    EXPECT_FALSE(doc.IsDirty());
    TraversalDocument again(files.Io());
    ASSERT_TRUE(again.Open("Characters/course.aetraversal").IsOk());
    EXPECT_EQ(again.Rules(), doc.Rules());
    EXPECT_FALSE(doc.Redo()) << "nothing left to redo";
    EXPECT_EQ(doc.AddRule(0, "third", Range("obstacle.height", 2.0, 3.0), "climb"), "");
    EXPECT_FALSE(doc.CanRedo()) << "a new edit drops what could be redone";
}

TEST_F(TraversalDocumentTest, ARefusedEditChangesNothingAndSaysWhy) {
    const TraversalRules before = doc.Rules();
    EXPECT_NE(doc.RenameRule(0, "bad id"), "");
    EXPECT_NE(doc.AddRule(0, "first", Range("obstacle.height", 0.0, 1.0), "t").find("exists already"), std::string::npos);
    EXPECT_NE(doc.AddRule(7, "x", Range("obstacle.height", 0.0, 1.0), "t"), "");
    EXPECT_NE(doc.AddRule(0, "x", Range("obstacle.height", 2.0, 1.0), "t").find("min is above max"), std::string::npos);
    EXPECT_NE(doc.AddRule(0, "x", Range("obstacle.nothing", 0.0, 1.0), "t").find("not a shape number"), std::string::npos);
    EXPECT_NE(doc.RemoveRule(0).find("at least one rule"), std::string::npos);
    EXPECT_NE(doc.RemoveCondition(0, 0).find("fit everywhere"), std::string::npos);
    EXPECT_NE(doc.RemoveTag(0, "traversal").find("at least one tag"), std::string::npos);
    EXPECT_NE(doc.RemoveTag(0, "other").find("no tag"), std::string::npos);
    EXPECT_NE(doc.SetCondition(0, 5U, Range("obstacle.height", 0.0, 1.0)).find("no condition 5"), std::string::npos);
    EXPECT_NE(doc.MoveRule(0, 3U), "");
    EXPECT_EQ(doc.Rules(), before);
    EXPECT_FALSE(doc.IsDirty());
    EXPECT_FALSE(doc.CanUndo());
}

TEST_F(TraversalDocumentTest, RulesCanBeDuplicatedMovedRenamedAndRemoved) {
    AddVault();   // first, vault
    ASSERT_EQ(doc.DuplicateRule(0), "");
    ASSERT_EQ(doc.Rules().rules.size(), 3U);
    EXPECT_EQ(doc.Rules().rules[1].id, "first_2");
    EXPECT_EQ(doc.Rules().rules[1].conditions, doc.Rules().rules[0].conditions);
    ASSERT_EQ(doc.MoveRule(1, 2), "");
    EXPECT_EQ(doc.Rules().rules[2].id, "first_2");
    ASSERT_EQ(doc.RenameRule(2, "step"), "");
    ASSERT_EQ(doc.RemoveRule(1), "");
    ASSERT_EQ(doc.Rules().rules.size(), 2U);
    EXPECT_EQ(doc.Rules().rules[1].id, "step");
    EXPECT_EQ(doc.RenameRule(0, "first"), "") << "the same name is no change";
}

TEST_F(TraversalDocumentTest, ConditionsAndTagsAreEditedInPlace) {
    ASSERT_EQ(doc.AddCondition(0, Range("partner.reach", 0.0, 1.0)), "") << "any graph number may be read";
    ASSERT_EQ(doc.Rules().rules[0].conditions.size(), 2U);
    ASSERT_EQ(doc.SetCondition(0, 0U, Range("obstacle.height", 0.4, 1.1)), "");
    EXPECT_EQ(doc.Rules().rules[0].conditions[0].max, 1.1);
    ASSERT_EQ(doc.RemoveCondition(0, 1U), "");
    ASSERT_EQ(doc.AddTag(0, "vault"), "");
    EXPECT_NE(doc.AddTag(0, "vault").find("twice"), std::string::npos);
    ASSERT_EQ(doc.RemoveTag(0, "traversal"), "");
    EXPECT_EQ(doc.Rules().rules[0].tags, std::vector<std::string>{"vault"});
    AddVault();
    ASSERT_EQ(doc.RenameTag("vault", "leap"), "");
    for (const TraversalRule& rule : doc.Rules().rules) {
        EXPECT_EQ(rule.tags, std::vector<std::string>{"leap"});
    }
    EXPECT_NE(doc.RenameTag("nothing", "x").find("no rule has the tag"), std::string::npos);
    ASSERT_EQ(doc.SetId("renamed"), "");
    EXPECT_EQ(doc.Rules().id, "renamed");
    EXPECT_NE(doc.SetId("bad id"), "");
}

TEST_F(TraversalDocumentTest, TheTestSaysWhichRulesFitAndWhyTheOthersDoNot) {
    AddVault();   // vault (0.8..1.6) at index 1... AddRule(0) inserts after rule 0
    const TraversalTestResult at1 = doc.Test(Numbers({{"obstacle.height", 0.9}}));
    ASSERT_EQ(at1.rows.size(), 2U);
    EXPECT_TRUE(at1.rows[0].fits);
    EXPECT_TRUE(at1.rows[1].fits);
    ASSERT_EQ(at1.ranked.size(), 2U);
    EXPECT_GE(at1.ranked[0].margin, at1.ranked[1].margin);
    EXPECT_NEAR(at1.rows[1].margin, 0.1, 1.0e-9);

    const TraversalTestResult high = doc.Test(Numbers({{"obstacle.height", 2.1}}));
    EXPECT_FALSE(high.rows[0].fits);
    EXPECT_NE(high.rows[0].reason.find("obstacle.height is 2.1, needs 0.5 to 1"), std::string::npos) << high.rows[0].reason;
    EXPECT_TRUE(high.ranked.empty());

    const TraversalTestResult none = doc.Test(Numbers({}));
    EXPECT_NE(none.rows[0].reason.find("no value for obstacle.height"), std::string::npos);
    const TraversalTestResult open = doc.Test({});
    EXPECT_FALSE(open.rows[0].fits);
}

TEST_F(TraversalDocumentTest, ProblemsReportRulesThatRepeatAnEarlierOne) {
    ASSERT_EQ(doc.DuplicateRule(0), "");
    const std::vector<TraversalProblem> problems = doc.Problems();
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_EQ(problems[0].kind, TraversalProblem::Kind::Repeated);
    EXPECT_EQ(problems[0].rule, 1);
    EXPECT_NE(problems[0].text.find("adds nothing"), std::string::npos);
}

// Against a real database ---------------------------------------------------------------------------------------

std::shared_ptr<PlainClip> MakeClip(const std::string& id, const float speed) {
    auto clip = std::make_shared<PlainClip>();
    clip->clipId = id;
    clip->durationSeconds = 3.0;
    clip->conformed = true;
    clip->rest = {Testing::RestBone{"Hips", -1, {0.0F, 1.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}},
                  Testing::RestBone{"LeftFoot", 0, {0.2F, -0.9F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}};
    const LocalTransform start{{0.0F, 1.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}};
    const LocalTransform end{{0.0F, 1.0F, 3.0F * speed}, {}, {1.0F, 1.0F, 1.0F}};
    clip->bones = {Testing::Track{"Hips", {{0.0, start}, {3.0, end}}}};
    return clip;
}

TEST_F(TraversalDocumentTest, AgainstADatabaseTheProblemsNameMissingTagsAndRulesNoClipServes) {
    SKIP_WITHOUT_RUST();
    PoseSchema schema;
    schema.id = "doc-test";
    schema.rootJoint = "Hips";
    schema.sampleRate = 30.0F;
    schema.tags = {"vault"};
    FeatureChannel velocity;
    velocity.id = "velocity";
    velocity.kind = ChannelKind::RootVelocity;
    schema.channels = {velocity};
    const auto vault = MakeClip("vault-a", 1.0F);
    const std::vector<BuildClip> clips{BuildClip{vault.get(), false, 1U, {}, false, {}}};
    BuildOptions options;
    options.index = IndexChoice::Linear;
    auto database = std::make_shared<PoseDatabase>();
    ASSERT_TRUE(BuildPoseDatabase(schema, clips, options, *database).IsOk());
    PoseDatabaseLibrary library;
    const std::vector<LibraryClip> bindings{{"vault-a", 1U, {}}};
    ASSERT_TRUE(library.Add("moves", database, bindings).IsOk());
    const std::shared_ptr<const LibraryEntry> entry = library.Find("moves");
    ASSERT_NE(entry, nullptr);

    AddVault();   // first (tag "traversal", not in the database), vault (tag "vault", served)
    const std::vector<TraversalProblem> problems = doc.Problems(entry.get());
    bool missingTag = false;
    bool unserved = false;
    for (const TraversalProblem& problem : problems) {
        missingTag = missingTag || (problem.kind == TraversalProblem::Kind::TagMissing && problem.text.find("traversal") != std::string::npos);
        unserved = unserved || (problem.kind == TraversalProblem::Kind::Unserved && problem.rule == 0);
        EXPECT_FALSE(problem.kind == TraversalProblem::Kind::Unserved && problem.rule == 1) << "the vault rule is served by vault-a";
    }
    EXPECT_TRUE(missingTag);
    EXPECT_TRUE(unserved);
}

} // namespace
} // namespace AE::PoseDrive
