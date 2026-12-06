// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_router_document.h"

#include <map>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

struct MemoryFiles final {
    std::map<std::string, std::string> files;
    DocumentIo Io() {
        DocumentIo io;
        io.read = [this](const std::string& path, std::uint32_t kind) -> std::optional<std::string> {
            const auto found = files.find(path);
            if (found == files.end() || kind != kPoseRouterKind) {
                return std::nullopt;
            }
            return found->second;
        };
        io.write = [this](const std::string& path, std::uint32_t kind, const std::string& payload) {
            if (kind != kPoseRouterKind) {
                return false;
            }
            files[path] = payload;
            return true;
        };
        return io;
    }
};

class RouterDocumentTest : public ::testing::Test {
protected:
    RouterDocumentTest() : doc(files.Io()) {}
    void SetUp() override {
        ASSERT_TRUE(CreateStarterPoseRouter(files.Io(), "Characters/hero_router.aeposerouter"));
        ASSERT_TRUE(doc.Open("Characters/hero_router.aeposerouter").IsOk());
    }
    MemoryFiles files;
    RouterDocument doc;
};

TEST_F(RouterDocumentTest, StarterIsOneEnumInputWithNoRowsAndTakesItsIdFromTheFile) {
    EXPECT_EQ(doc.Table().id, "hero_router");
    ASSERT_EQ(doc.Table().inputs.size(), 1U);
    EXPECT_EQ(doc.Table().inputs[0].kind, RouterInputKind::Enum);
    EXPECT_TRUE(doc.Table().routes.empty());
    EXPECT_FALSE(doc.IsDirty());
}

TEST_F(RouterDocumentTest, OpenRefusesWhatIsNotARouter) {
    files.files["bad.aeposerouter"] = "{ not json";
    RouterDocument other(files.Io());
    EXPECT_FALSE(other.Open("bad.aeposerouter").IsOk());
    EXPECT_FALSE(other.Open("missing.aeposerouter").IsOk());
    EXPECT_FALSE(other.IsOpen());
}

TEST_F(RouterDocumentTest, EditsSaveAndReadBackIdentically) {
    ASSERT_EQ(doc.AddValue(0, "Crouch", 1.0), "");
    ASSERT_EQ(doc.AddInput("airborne", RouterInputKind::Flag), "");
    ASSERT_EQ(doc.AddRoute(-1, "ground", ""), "");
    ASSERT_EQ(doc.SetCell(0, 0, RouterCell{RouterCellOp::Is, {"Crouch"}, 0.0, 0.0}), "");
    EXPECT_TRUE(doc.IsDirty());
    ASSERT_TRUE(doc.Save().IsOk());
    EXPECT_FALSE(doc.IsDirty());
    RouterDocument again(files.Io());
    ASSERT_TRUE(again.Open("Characters/hero_router.aeposerouter").IsOk());
    EXPECT_EQ(again.Table(), doc.Table());
}

TEST_F(RouterDocumentTest, InvalidEditsAreRefusedAndChangeNothing) {
    const Router before = doc.Table();
    EXPECT_NE(doc.AddValue(0, "Default", 5.0), "");          // same name twice
    EXPECT_NE(doc.AddValue(0, "Other", 0.0), "");            // same number twice
    EXPECT_NE(doc.AddInput("state", RouterInputKind::Flag), "");  // same input twice
    EXPECT_NE(doc.RenameInput(0, "has space"), "");
    EXPECT_NE(doc.AddRoute(-1, "", ""), "");                 // no result
    EXPECT_NE(doc.AddRoute(-1, "a", "b"), "");               // two results
    EXPECT_NE(doc.RemoveRoute(3), "");
    EXPECT_EQ(doc.Table(), before);
    EXPECT_FALSE(doc.CanUndo());
}

TEST_F(RouterDocumentTest, CellThatDoesNotFitItsColumnIsRefused) {
    ASSERT_EQ(doc.AddRoute(-1, "a", ""), "");
    EXPECT_NE(doc.SetCell(0, 0, RouterCell{RouterCellOp::Is, {"Nope"}, 0.0, 0.0}), "");
    EXPECT_NE(doc.SetCell(0, 0, RouterCell{RouterCellOp::Range, {}, 0.0, 1.0}), "");
    EXPECT_EQ(doc.Table().routes[0].cells[0].op, RouterCellOp::Any);
}

TEST_F(RouterDocumentTest, AddingAndRemovingAnInputKeepsEveryRowWhole) {
    ASSERT_EQ(doc.AddRoute(-1, "a", ""), "");
    ASSERT_EQ(doc.AddRoute(0, "b", ""), "");
    ASSERT_EQ(doc.AddInput("speed", RouterInputKind::Number), "");
    EXPECT_EQ(doc.Table().routes[0].cells.size(), 2U);
    ASSERT_EQ(doc.SetCell(1, 1, RouterCell{RouterCellOp::Range, {}, 0.0, 2.0}), "");
    ASSERT_EQ(doc.RemoveInput(0), "");
    EXPECT_EQ(doc.Table().routes[1].cells.size(), 1U);
    EXPECT_EQ(doc.Table().routes[1].cells[0].op, RouterCellOp::Range);
    // The last input cannot go: a router needs one.
    EXPECT_NE(doc.RemoveInput(0), "");
}

TEST_F(RouterDocumentTest, RenamingAValueFollowsIntoTheCellsAndRemovingAUsedOneIsRefused) {
    ASSERT_EQ(doc.AddValue(0, "Crouch", 1.0), "");
    ASSERT_EQ(doc.AddRoute(-1, "a", ""), "");
    ASSERT_EQ(doc.SetCell(0, 0, RouterCell{RouterCellOp::OneOf, {"Default", "Crouch"}, 0.0, 0.0}), "");
    EXPECT_NE(doc.RemoveValue(0, "Crouch"), "");
    ASSERT_EQ(doc.RenameValue(0, "Crouch", "Low"), "");
    EXPECT_EQ(doc.Table().routes[0].cells[0].names, (std::vector<std::string>{"Default", "Low"}));
    ASSERT_EQ(doc.SetCell(0, 0, RouterCell{}), "");
    EXPECT_EQ(doc.RemoveValue(0, "Low"), "");
}

TEST_F(RouterDocumentTest, RowsAreAddedDuplicatedMovedRenamedAndRemoved) {
    ASSERT_EQ(doc.AddRoute(-1, "a", ""), "");
    ASSERT_EQ(doc.AddRoute(0, "b", ""), "");
    ASSERT_EQ(doc.AddRoute(1, "", "nested"), "");
    ASSERT_EQ(doc.Table().routes.size(), 3U);
    EXPECT_EQ(doc.Table().routes[2].router, "nested");
    ASSERT_EQ(doc.RenameRoute(0, "first"), "");
    ASSERT_EQ(doc.DuplicateRoute(0), "");
    EXPECT_EQ(doc.Table().routes.size(), 4U);
    EXPECT_NE(doc.Table().routes[1].id, "first");           // a copy gets its own id
    EXPECT_EQ(doc.Table().routes[1].database, "a");
    ASSERT_EQ(doc.MoveRoute(0, 3), "");
    EXPECT_EQ(doc.Table().routes[3].id, "first");
    ASSERT_EQ(doc.SetResult(3, "", "other"), "");
    EXPECT_EQ(doc.Table().routes[3].router, "other");
    EXPECT_TRUE(doc.Table().routes[3].database.empty());
    EXPECT_NE(doc.RenameRoute(0, doc.Table().routes[1].id), "");  // names are unique
    ASSERT_EQ(doc.RemoveRoute(3), "");
    EXPECT_EQ(doc.Table().routes.size(), 3U);
}

TEST_F(RouterDocumentTest, UndoAndRedoWalkTheEdits) {
    ASSERT_EQ(doc.AddRoute(-1, "a", ""), "");
    ASSERT_EQ(doc.AddRoute(0, "b", ""), "");
    EXPECT_TRUE(doc.Undo());
    EXPECT_EQ(doc.Table().routes.size(), 1U);
    EXPECT_TRUE(doc.Redo());
    EXPECT_EQ(doc.Table().routes.size(), 2U);
    EXPECT_TRUE(doc.Undo());
    ASSERT_EQ(doc.AddRoute(-1, "c", ""), "");
    EXPECT_FALSE(doc.CanRedo());                              // a new edit drops the redo history
    EXPECT_TRUE(doc.Undo());
    EXPECT_TRUE(doc.Undo());
    EXPECT_FALSE(doc.Undo());
    EXPECT_FALSE(doc.IsDirty());
}

TEST_F(RouterDocumentTest, BulkFillMakesARowForEveryCombinationAndSkipsExistingOnes) {
    ASSERT_EQ(doc.AddValue(0, "Crouch", 1.0), "");
    ASSERT_EQ(doc.AddInput("gait", RouterInputKind::Enum), "");
    ASSERT_EQ(doc.RenameValue(1, "Default", "Walk"), "");
    ASSERT_EQ(doc.AddValue(1, "Run", 1.0), "");
    ASSERT_EQ(doc.AddValue(1, "Sprint", 2.0), "");
    std::size_t added = 0U;
    ASSERT_EQ(doc.BulkFill({0, 1}, "{state}_{gait}", "locomotion", "", 100U, &added), "");
    EXPECT_EQ(added, 6U);
    ASSERT_EQ(doc.Table().routes.size(), 6U);
    EXPECT_EQ(doc.Table().routes[0].id, "Default_Walk");
    EXPECT_EQ(doc.Table().routes[5].id, "Crouch_Sprint");
    EXPECT_EQ(doc.Table().routes[5].cells[1].names, (std::vector<std::string>{"Sprint"}));
    // Every combination is now accepted.
    EXPECT_TRUE(doc.Problems().empty());
    // Doing it again adds nothing.
    ASSERT_EQ(doc.BulkFill({0, 1}, "{state}_{gait}", "locomotion", "", 100U, &added), "");
    EXPECT_EQ(added, 0U);
    EXPECT_EQ(doc.Table().routes.size(), 6U);
    EXPECT_TRUE(doc.Undo());
}

TEST_F(RouterDocumentTest, BulkFillRefusesWhatIsTooBigOrNotFillable) {
    ASSERT_EQ(doc.AddValue(0, "Crouch", 1.0), "");
    ASSERT_EQ(doc.AddInput("speed", RouterInputKind::Number), "");
    EXPECT_NE(doc.BulkFill({}, "", "a", "", 100U), "");
    EXPECT_NE(doc.BulkFill({1}, "", "a", "", 100U), "");     // number
    EXPECT_NE(doc.BulkFill({9}, "", "a", "", 100U), "");     // no such input
    EXPECT_NE(doc.BulkFill({0}, "", "a", "", 1U), "");       // 2 rows, cap 1
    EXPECT_NE(doc.BulkFill({0}, "", "", "", 100U), "");      // no result
    EXPECT_TRUE(doc.Table().routes.empty());
}

TEST_F(RouterDocumentTest, ProblemsNameUnreachableRowsAndUncoveredCombinations) {
    ASSERT_EQ(doc.AddValue(0, "Crouch", 1.0), "");
    ASSERT_EQ(doc.AddRoute(-1, "everything", ""), "");
    ASSERT_EQ(doc.AddRoute(0, "never", ""), "");
    auto problems = doc.Problems();
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_EQ(problems[0].kind, RouterProblem::Kind::Unreachable);
    EXPECT_EQ(problems[0].route, 1);
    ASSERT_EQ(doc.RemoveRoute(1), "");
    ASSERT_EQ(doc.SetCell(0, 0, RouterCell{RouterCellOp::Is, {"Crouch"}, 0.0, 0.0}), "");
    problems = doc.Problems();
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_EQ(problems[0].kind, RouterProblem::Kind::Uncovered);
    EXPECT_NE(problems[0].text.find("state=Default"), std::string::npos);
}

TEST_F(RouterDocumentTest, TestSaysWhichRowWinsAndWhyTheOnesAboveDidNot) {
    ASSERT_EQ(doc.AddValue(0, "Crouch", 1.0), "");
    ASSERT_EQ(doc.AddInput("speed", RouterInputKind::Number), "");
    ASSERT_EQ(doc.AddRoute(-1, "crouching", ""), "");
    ASSERT_EQ(doc.AddRoute(0, "fast", ""), "");
    ASSERT_EQ(doc.AddRoute(1, "rest", ""), "");
    ASSERT_EQ(doc.SetCell(0, 0, RouterCell{RouterCellOp::Is, {"Crouch"}, 0.0, 0.0}), "");
    ASSERT_EQ(doc.SetCell(1, 1, RouterCell{RouterCellOp::Range, {}, 3.0, 9.0}), "");
    const RouterTestResult result = doc.Test({{"state", 0.0}, {"speed", 5.0}});
    ASSERT_TRUE(result.match.Found());
    ASSERT_EQ(result.rows.size(), 3U);
    EXPECT_FALSE(result.rows[0].holds);
    EXPECT_EQ(result.rows[0].failedInput, "state");
    EXPECT_TRUE(result.rows[1].holds);
    // "fast" is above "rest" and holds, so it wins: rows go from the top.
    EXPECT_EQ(result.match.route, 1);
    EXPECT_EQ(result.match.routeId, "route_2");
    EXPECT_EQ(result.match.database, "fast");
    // A missing input is told apart from a failed one.
    const RouterTestResult missing = doc.Test({{"state", 0.0}});
    EXPECT_TRUE(missing.rows[1].inputMissing);
    EXPECT_EQ(missing.match.route, 2);
}

TEST_F(RouterDocumentTest, SaveRefusesWhatIsNotOpenAndReportsAWriteThatFails) {
    RouterDocument closed(files.Io());
    EXPECT_FALSE(closed.Save().IsOk());
    DocumentIo io = files.Io();
    io.write = [](const std::string&, std::uint32_t, const std::string&) { return false; };
    RouterDocument stuck(io);
    ASSERT_TRUE(stuck.Open("Characters/hero_router.aeposerouter").IsOk());
    ASSERT_EQ(stuck.AddRoute(-1, "a", ""), "");
    EXPECT_EQ(stuck.Save().code, DocumentCode::CannotWrite);
    EXPECT_TRUE(stuck.IsDirty());
}

} // namespace
} // namespace AE::PoseDrive
