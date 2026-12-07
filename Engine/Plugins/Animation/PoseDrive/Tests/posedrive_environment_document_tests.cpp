// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_environment_document.h"

#include <cmath>
#include <map>
#include <string>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

struct Fixture final {
    std::map<std::string, std::string> files;
    std::filesystem::path path{"Yard.aeenvironment"};
    DocumentIo io;

    Fixture() {
        io.read = [this](const std::string& file, std::uint32_t kind) -> std::optional<std::string> {
            const auto found = files.find(file);
            if (found == files.end() || kind != kPoseEnvironmentKind) {
                return std::nullopt;
            }
            return found->second;
        };
        io.write = [this](const std::string& file, std::uint32_t kind, const std::string& payload) {
            if (kind != kPoseEnvironmentKind) {
                return false;
            }
            files[file] = payload;
            return true;
        };
    }
};

TEST(EnvironmentDocumentTest, AStarterFileOpensAndMeasuresItsWall) {
    Fixture f;
    ASSERT_TRUE(CreateStarterEnvironmentProfile(f.io, f.path));
    EnvironmentDocument document(f.io);
    ASSERT_TRUE(document.Open(f.path).IsOk());
    EXPECT_EQ(document.Profile().id, "Yard");
    EXPECT_FALSE(document.IsDirty());
    EXPECT_TRUE(document.Problems().empty());
    const SceneMeasurement measured = document.Measure({0.0F, 0.0F, 0.0F}, 0.0F);
    EXPECT_TRUE(measured.shape.obstacle.present);
    EXPECT_NEAR(measured.shape.obstacle.height, 1.0F, 0.15F);
    const std::vector<MeasuredNumber> numbers = EnvironmentDocument::Numbers(measured);
    ASSERT_FALSE(numbers.empty());
    EXPECT_EQ(numbers.front().name, "env.groundHeight");
    bool height = false;
    for (const MeasuredNumber& number : numbers) {
        height = height || (number.name == "obstacle.height" && std::fabs(number.value - 1.0) < 0.15);
    }
    EXPECT_TRUE(height);
}

TEST(EnvironmentDocumentTest, EveryEditIsOneUndoStepAndSavesAndReloads) {
    Fixture f;
    ASSERT_TRUE(CreateStarterEnvironmentProfile(f.io, f.path));
    EnvironmentDocument document(f.io);
    ASSERT_TRUE(document.Open(f.path).IsOk());

    ProbeSettings probe = document.Profile().probe;
    probe.wallRange = 4.0F;
    EXPECT_EQ(document.SetProbe(probe), "");
    ShapeSettings shape = document.Profile().shape;
    shape.faceHeights = {0.3F, 1.2F};
    EXPECT_EQ(document.SetShape(shape), "");
    EXPECT_EQ(document.AddBox(SceneBox{"", {3.0F, 0.5F, 3.0F}, {1.0F, 1.0F, 1.0F}, 0.3F}), "");
    EXPECT_EQ(document.Profile().scene.back().id, "box");
    EXPECT_EQ(document.DuplicateBox(2U), "");
    EXPECT_EQ(document.Profile().scene[3].id, "box_2");
    EXPECT_TRUE(document.IsDirty());

    ASSERT_TRUE(document.Save().IsOk());
    EXPECT_FALSE(document.IsDirty());
    EnvironmentDocument again(f.io);
    ASSERT_TRUE(again.Open(f.path).IsOk());
    EXPECT_EQ(again.Profile(), document.Profile());

    EXPECT_TRUE(document.Undo());
    EXPECT_EQ(document.Profile().scene.size(), 3U);
    EXPECT_TRUE(document.IsDirty());
    EXPECT_TRUE(document.Redo());
    EXPECT_EQ(document.Profile().scene.size(), 4U);
    EXPECT_FALSE(document.IsDirty());
    while (document.Undo()) {
    }
    EXPECT_EQ(document.Profile().probe.wallRange, 2.5F);
}

TEST(EnvironmentDocumentTest, AnEditThatWouldBreakTheProfileIsRefusedAndChangesNothing) {
    Fixture f;
    ASSERT_TRUE(CreateStarterEnvironmentProfile(f.io, f.path));
    EnvironmentDocument document(f.io);
    ASSERT_TRUE(document.Open(f.path).IsOk());
    const EnvironmentProfile before = document.Profile();

    ProbeSettings probe;
    probe.waistHeight = 0.0F;
    EXPECT_NE(document.SetProbe(probe), "");
    ShapeSettings shape;
    shape.step = 0.001F;
    EXPECT_NE(document.SetShape(shape), "");
    EXPECT_NE(document.AddBox(SceneBox{"wall", {}, {1.0F, 1.0F, 1.0F}, 0.0F}).find("exists already"), std::string::npos);
    EXPECT_NE(document.AddBox(SceneBox{"flat", {}, {1.0F, 0.0F, 1.0F}, 0.0F}), "");
    EXPECT_NE(document.UpdateBox(0U, SceneBox{"wall", {0.0F, -0.5F, 0.0F}, {40.0F, 1.0F, 40.0F}, 0.0F}).find("exists already"), std::string::npos);
    EXPECT_NE(document.UpdateBox(9U, SceneBox{}).find("no box 9"), std::string::npos);
    EXPECT_NE(document.RemoveBox(9U).find("no box 9"), std::string::npos);
    EXPECT_NE(document.SetId("bad id"), "");
    EXPECT_EQ(document.Profile(), before);
    EXPECT_FALSE(document.CanUndo());
    EXPECT_FALSE(document.IsDirty());
}

TEST(EnvironmentDocumentTest, ProblemsSayWhatIsWorthKnowing) {
    Fixture f;
    ASSERT_TRUE(CreateStarterEnvironmentProfile(f.io, f.path));
    EnvironmentDocument document(f.io);
    ASSERT_TRUE(document.Open(f.path).IsOk());
    EXPECT_TRUE(document.Problems().empty());

    ASSERT_EQ(document.RemoveBox(0U), "");   // no floor
    auto problems = document.Problems();
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_NE(problems[0].find("no ground"), std::string::npos);
    ASSERT_EQ(document.RemoveBox(0U), "");   // no boxes
    problems = document.Problems();
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_NE(problems[0].find("no boxes"), std::string::npos);

    ProbeSettings probe = document.Profile().probe;
    probe.wallRange = 1.0F;
    ASSERT_EQ(document.SetProbe(probe), "");
    problems = document.Problems();
    bool shorter = false;
    for (const std::string& problem : problems) {
        shorter = shorter || problem.find("shorter") != std::string::npos;
    }
    EXPECT_TRUE(shorter);
}

TEST(EnvironmentDocumentTest, TheViewHasTheBoxesTheCharacterAndTheRays) {
    Fixture f;
    ASSERT_TRUE(CreateStarterEnvironmentProfile(f.io, f.path));
    EnvironmentDocument document(f.io);
    ASSERT_TRUE(document.Open(f.path).IsOk());
    const std::vector<ViewSegment> segments = document.Segments({0.0F, 0.0F, 0.0F}, 0.0F);
    const std::size_t faceRays = document.Profile().shape.faceHeights.size();   // all below maxHeight
    // 12 edges a box, two lines for the character, six environment rays and one shape ray per face height.
    EXPECT_EQ(segments.size(), 2U * 12U + 2U + 6U + faceRays);
    // The forward waist ray stops at the wall (1.8 m ahead), in green.
    bool stopsAtWall = false;
    for (const ViewSegment& segment : segments) {
        stopsAtWall = stopsAtWall || (std::fabs(segment.to.z - 1.8F) < 0.01F && std::fabs(segment.from.z) < 0.01F && segment.color.y > 0.7F &&
                                      std::fabs(segment.from.y - document.Profile().probe.waistHeight) < 0.01F);
    }
    EXPECT_TRUE(stopsAtWall);
}

TEST(EnvironmentDocumentTest, AFileThatIsNotAProfileIsRefused) {
    Fixture f;
    EnvironmentDocument document(f.io);
    EXPECT_FALSE(document.Open(f.path).IsOk());
    EXPECT_FALSE(document.IsOpen());
    EXPECT_NE(document.SetId("x"), "");
    EXPECT_FALSE(document.Save().IsOk());
}

} // namespace
} // namespace AE::PoseDrive
