// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_environment_profile.h"

#include <limits>
#include <string>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

EnvironmentProfile MakeProfile() {
    EnvironmentProfile profile;
    profile.id = "yard";
    profile.probe.wallRange = 3.0F;
    profile.shape.faceRange = 4.0F;
    profile.shape.faceHeights = {0.2F, 0.8F, 1.6F};
    profile.scene = {SceneBox{"wall", {0.0F, 0.5F, 2.0F}, {3.0F, 1.0F, 0.4F}, 0.0F},
                     SceneBox{"crate", {1.5F, 0.4F, 1.0F}, {0.8F, 0.8F, 0.8F}, 0.5F}};
    return profile;
}

TEST(EnvironmentProfileTest, AGoodProfileIsValidAndRoundTripsThroughJson) {
    const EnvironmentProfile profile = MakeProfile();
    ASSERT_EQ(ValidateEnvironmentProfile(profile), "");
    EnvironmentProfile back;
    const EnvironmentResult result = ParseEnvironmentProfile(WriteEnvironmentProfileJson(profile), back);
    ASSERT_TRUE(result.IsValid()) << result.field << ": " << result.message;
    EXPECT_EQ(back, profile);
}

TEST(EnvironmentProfileTest, OnlyTheIdIsRequiredAndTheRestKeepsItsDefaults) {
    EnvironmentProfile profile;
    const EnvironmentResult result = ParseEnvironmentProfile(R"({"schemaVersion":1,"id":"plain"})", profile);
    ASSERT_TRUE(result.IsValid()) << result.message;
    EXPECT_EQ(profile.id, "plain");
    EXPECT_EQ(profile.probe, ProbeSettings{});
    EXPECT_EQ(profile.shape, ShapeSettings{});
    EXPECT_TRUE(profile.scene.empty());
    EXPECT_EQ(ValidateEnvironmentProfile(profile), "");
}

TEST(EnvironmentProfileTest, PartialSectionsChangeOnlyWhatTheyName) {
    EnvironmentProfile profile;
    const EnvironmentResult result =
        ParseEnvironmentProfile(R"({"schemaVersion":1,"id":"p","probe":{"wallRange":5},"shape":{"gapRange":10,"faceHeights":[0.3]}})", profile);
    ASSERT_TRUE(result.IsValid()) << result.message;
    EXPECT_EQ(profile.probe.wallRange, 5.0F);
    EXPECT_EQ(profile.probe.groundRange, ProbeSettings{}.groundRange);
    EXPECT_EQ(profile.shape.gapRange, 10.0F);
    ASSERT_EQ(profile.shape.faceHeights.size(), 1U);
    EXPECT_EQ(profile.shape.faceHeights[0], 0.3F);
}

TEST(EnvironmentProfileTest, ValidationSaysWhatIsWrong) {
    EnvironmentProfile profile = MakeProfile();
    profile.id = "bad id";
    EXPECT_NE(ValidateEnvironmentProfile(profile), "");
    profile = MakeProfile();
    profile.probe.waistHeight = 0.0F;
    EXPECT_NE(ValidateEnvironmentProfile(profile).find("waistHeight"), std::string::npos);
    profile = MakeProfile();
    profile.shape.step = 0.001F;
    EXPECT_NE(ValidateEnvironmentProfile(profile).find("shape:"), std::string::npos);
    profile = MakeProfile();
    profile.scene[1].id = "wall";
    EXPECT_NE(ValidateEnvironmentProfile(profile).find("repeated"), std::string::npos);
    profile = MakeProfile();
    profile.scene[0].size.y = 0.0F;
    EXPECT_NE(ValidateEnvironmentProfile(profile).find("size"), std::string::npos);
    profile = MakeProfile();
    profile.scene[0].yaw = std::numeric_limits<float>::quiet_NaN();
    EXPECT_NE(ValidateEnvironmentProfile(profile), "");
    profile = MakeProfile();
    profile.scene.assign(kMaximumSceneBoxes + 1U, SceneBox{});
    EXPECT_NE(ValidateEnvironmentProfile(profile), "");
}

TEST(EnvironmentProfileTest, ParsingIsStrictAndNamesTheField) {
    EnvironmentProfile profile = MakeProfile();
    const EnvironmentProfile before = profile;
    const auto parse = [&profile](const std::string& json) { return ParseEnvironmentProfile(json, profile); };

    EXPECT_EQ(parse("{").code, EnvironmentCode::ParseError);
    EXPECT_EQ(parse("[]").code, EnvironmentCode::WrongType);
    EXPECT_EQ(parse(R"({"id":"x"})").code, EnvironmentCode::MissingField);
    EXPECT_EQ(parse(R"({"schemaVersion":2,"id":"x"})").code, EnvironmentCode::OutOfRange);
    EnvironmentResult result = parse(R"({"schemaVersion":1,"id":"x","extra":1})");
    EXPECT_EQ(result.code, EnvironmentCode::UnknownField);
    result = parse(R"({"schemaVersion":1,"id":"x","probe":{"wallRang":1}})");
    EXPECT_EQ(result.code, EnvironmentCode::UnknownField);
    EXPECT_EQ(result.field, "probe.wallRang");
    result = parse(R"({"schemaVersion":1,"id":"x","probe":{"wallRange":"far"}})");
    EXPECT_EQ(result.code, EnvironmentCode::WrongType);
    EXPECT_EQ(result.field, "probe.wallRange");
    result = parse(R"({"schemaVersion":1,"id":"x","scene":[{"id":"a","center":[0,0],"size":[1,1,1]}]})");
    EXPECT_EQ(result.code, EnvironmentCode::WrongType);
    EXPECT_EQ(result.field, "scene[0].center");
    result = parse(R"({"schemaVersion":1,"id":"x","scene":[{"id":"a","size":[1,0,1]}]})");
    EXPECT_EQ(result.code, EnvironmentCode::Invalid);
    result = parse(R"({"schemaVersion":1,"id":"x","probe":{"groundRange":900}})");
    EXPECT_EQ(result.code, EnvironmentCode::Invalid);
    // A refused file leaves the output as it was.
    EXPECT_EQ(profile, before);
}

} // namespace
} // namespace AE::PoseDrive
