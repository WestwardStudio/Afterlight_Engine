// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_library.h"

#include "posedrive_database_builder.h"
#include "posedrive_schema.h"
#include "posedrive_test_clip.h"

#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

using Testing::PlainClip;

#define SKIP_WITHOUT_RUST()                                  \
    if (!Native::IsAvailable()) {                            \
        GTEST_SKIP() << "the Rust core is not in this build"; \
    }

FeatureChannel Channel(const std::string& id, const ChannelKind kind, const float weight = 1.0F) {
    FeatureChannel channel;
    channel.id = id;
    channel.kind = kind;
    channel.weight = weight;
    if (ChannelKindUsesJoint(kind)) {
        channel.joint = "LeftFoot";
    }
    return channel;
}

PoseSchema BaseSchema() {
    PoseSchema schema;
    schema.id = "base";
    schema.rootJoint = "Hips";
    schema.channels = {Channel("velocity", ChannelKind::RootVelocity, 2.0F), Channel("foot", ChannelKind::JointPosition, 3.0F),
                       Channel("path", ChannelKind::TrajectoryPosition)};
    schema.channels[2].offsetsSeconds = {0.5F, 1.0F};
    return schema;
}

// Groups --------------------------------------------------------------------------------------------------------

TEST(PoseDriveChannelGroup, AGroupsWeightMultipliesTheWeightOfEachChannel) {
    PoseSchema schema = BaseSchema();
    schema.groups = {ChannelGroup{"body", 0.5F, {"velocity", "foot"}}};
    CompiledSchema compiled;
    ASSERT_TRUE(CompilePoseSchema(schema, compiled).IsValid());
    ASSERT_EQ(compiled.blocks.size(), 4U);
    EXPECT_FLOAT_EQ(compiled.blocks[0].weight, 1.0F);   // 2 * 0.5
    EXPECT_FLOAT_EQ(compiled.blocks[1].weight, 1.5F);   // 3 * 0.5
    EXPECT_FLOAT_EQ(compiled.blocks[2].weight, 1.0F);   // not in a group
}

TEST(PoseDriveChannelGroup, ASchemaWithoutGroupsIsUnchangedAndOneWithGroupsMeansSomethingElse) {
    const PoseSchema plain = BaseSchema();
    EXPECT_EQ(SerializePoseSchema(plain).find("groups"), std::string::npos);
    PoseSchema grouped = plain;
    grouped.groups = {ChannelGroup{"body", 1.0F, {"velocity"}}};
    CompiledSchema a;
    CompiledSchema b;
    ASSERT_TRUE(CompilePoseSchema(plain, a).IsValid());
    ASSERT_TRUE(CompilePoseSchema(grouped, b).IsValid());
    EXPECT_EQ(a.layoutHash, b.layoutHash) << "a group of weight 1 changes no number in a row";
    grouped.groups[0].weight = 2.0F;
    ASSERT_TRUE(CompilePoseSchema(grouped, b).IsValid());
    EXPECT_NE(a.layoutHash, b.layoutHash);
}

TEST(PoseDriveChannelGroup, GroupsSurviveTheJsonRoundTrip) {
    PoseSchema schema = BaseSchema();
    schema.groups = {ChannelGroup{"body", 0.25F, {"velocity", "foot"}}, ChannelGroup{"route", 4.0F, {"path"}}};
    PoseSchema read;
    const SchemaResult result = ParsePoseSchema(SerializePoseSchema(schema), read);
    ASSERT_TRUE(result.IsValid()) << result.field << ": " << result.message;
    EXPECT_EQ(read, schema);
}

TEST(PoseDriveChannelGroup, AGroupThatCannotWorkIsRefusedWithItsPlace) {
    const auto problem = [](const std::vector<ChannelGroup>& groups) {
        PoseSchema schema = BaseSchema();
        schema.groups = groups;
        return ValidatePoseSchema(schema);
    };
    EXPECT_TRUE(problem({ChannelGroup{"a", 1.0F, {"velocity"}}}).IsValid());
    EXPECT_EQ(problem({ChannelGroup{"A b", 1.0F, {"velocity"}}}).code, SchemaCode::InvalidIdentifier);
    EXPECT_EQ(problem({ChannelGroup{"a", 1.0F, {"velocity"}}, ChannelGroup{"a", 1.0F, {"foot"}}}).code, SchemaCode::DuplicateName);
    EXPECT_EQ(problem({ChannelGroup{"a", 1.0F, {"velocity"}}, ChannelGroup{"b", 1.0F, {"velocity"}}}).code, SchemaCode::DuplicateName);
    EXPECT_EQ(problem({ChannelGroup{"a", 1.0F, {"velocity", "velocity"}}}).code, SchemaCode::DuplicateName);
    EXPECT_EQ(problem({ChannelGroup{"a", 1.0F, {"nothing"}}}).code, SchemaCode::InvalidIdentifier);
    EXPECT_EQ(problem({ChannelGroup{"a", 1.0F, {}}}).code, SchemaCode::OutOfRange);
    EXPECT_EQ(problem({ChannelGroup{"a", -1.0F, {"velocity"}}}).code, SchemaCode::OutOfRange);
    EXPECT_EQ(problem({ChannelGroup{"a", 101.0F, {"velocity"}}}).code, SchemaCode::OutOfRange);
    EXPECT_EQ(problem({ChannelGroup{"a", 1.0F, {"velocity"}}}).field, "");
    EXPECT_EQ(problem({ChannelGroup{"a", -1.0F, {"velocity"}}}).field, "groups[0].weight");
}

TEST(PoseDriveChannelGroup, TheFileFormatNamesWhatIsWrong) {
    PoseSchema read;
    const SchemaResult unknown = ParsePoseSchema(
        R"({"schemaVersion":1,"id":"x","rootJoint":"Hips","channels":[{"id":"v","kind":"rootVelocity"}],"groups":[{"id":"g","channels":["v"],"colour":1}]})", read);
    EXPECT_EQ(unknown.code, SchemaCode::UnknownField);
    const SchemaResult missing = ParsePoseSchema(
        R"({"schemaVersion":1,"id":"x","rootJoint":"Hips","channels":[{"id":"v","kind":"rootVelocity"}],"groups":[{"id":"g"}]})", read);
    EXPECT_EQ(missing.code, SchemaCode::MissingField);
    const SchemaResult fine = ParsePoseSchema(
        R"({"schemaVersion":1,"id":"x","rootJoint":"Hips","channels":[{"id":"v","kind":"rootVelocity"}],"groups":[{"id":"g","channels":["v"]}]})", read);
    ASSERT_TRUE(fine.IsValid()) << fine.message;
    EXPECT_FLOAT_EQ(read.groups[0].weight, 1.0F);
}

// Alignment -----------------------------------------------------------------------------------------------------

TEST(PoseDriveAlignmentPad, AChannelStartsOnAMultipleOfItsAlignment) {
    PoseSchema schema = BaseSchema();
    schema.channels[1].alignTo = 4U;   // after velocity (3 values) one pad, then the foot at 4
    schema.channels[2].alignTo = 8U;   // foot ends at 7: one pad, path starts at 8
    CompiledSchema compiled;
    ASSERT_TRUE(CompilePoseSchema(schema, compiled).IsValid());
    ASSERT_EQ(compiled.blocks.size(), 6U);
    EXPECT_EQ(compiled.blocks[1].kind, ChannelKind::AlignmentPad);
    EXPECT_EQ(compiled.blocks[1].channelIndex, -1);
    EXPECT_EQ(compiled.blocks[1].weight, 0.0F);
    EXPECT_EQ(compiled.blocks[2].kind, ChannelKind::JointPosition);
    EXPECT_EQ(compiled.blocks[3].kind, ChannelKind::AlignmentPad);
    EXPECT_EQ(compiled.blocks[4].kind, ChannelKind::TrajectoryPosition);
    EXPECT_EQ(compiled.dimensions, 3U + 1U + 3U + 1U + 4U);
    EXPECT_EQ(compiled.dimensions, 12U);
}

TEST(PoseDriveAlignmentPad, AnAlreadyAlignedChannelGetsNoPadAndTheDefaultAddsNone) {
    PoseSchema schema = BaseSchema();
    CompiledSchema plain;
    ASSERT_TRUE(CompilePoseSchema(schema, plain).IsValid());
    schema.channels[0].alignTo = 16U;   // the first channel starts at 0
    schema.channels[2].alignTo = 1U;
    CompiledSchema same;
    ASSERT_TRUE(CompilePoseSchema(schema, same).IsValid());
    EXPECT_EQ(plain.layoutHash, same.layoutHash);
    EXPECT_EQ(same.blocks.size(), plain.blocks.size());
}

TEST(PoseDriveAlignmentPad, PaddingChangesTheLayoutAndIsKeptByTheFileFormat) {
    PoseSchema schema = BaseSchema();
    CompiledSchema plain;
    ASSERT_TRUE(CompilePoseSchema(schema, plain).IsValid());
    schema.channels[1].alignTo = 4U;
    CompiledSchema padded;
    ASSERT_TRUE(CompilePoseSchema(schema, padded).IsValid());
    EXPECT_NE(plain.layoutHash, padded.layoutHash);
    PoseSchema read;
    ASSERT_TRUE(ParsePoseSchema(SerializePoseSchema(schema), read).IsValid());
    EXPECT_EQ(read, schema);
    EXPECT_EQ(SerializePoseSchema(BaseSchema()).find("alignTo"), std::string::npos);
}

TEST(PoseDriveAlignmentPad, OnlyAWholePowerOfTwoUpToSixteenIsAccepted) {
    for (const std::uint32_t value : {0U, 3U, 5U, 6U, 12U, 32U, 64U}) {
        PoseSchema schema = BaseSchema();
        schema.channels[1].alignTo = value;
        const SchemaResult result = ValidatePoseSchema(schema);
        EXPECT_EQ(result.code, SchemaCode::OutOfRange) << value;
        EXPECT_EQ(result.field, "channels[1].alignTo") << value;
    }
    for (const std::uint32_t value : {1U, 2U, 4U, 8U, 16U}) {
        PoseSchema schema = BaseSchema();
        schema.channels[1].alignTo = value;
        EXPECT_TRUE(ValidatePoseSchema(schema).IsValid()) << value;
    }
}

TEST(PoseDriveAlignmentPad, ThePadIsNotAChannelAUserCanName) {
    PoseSchema schema = BaseSchema();
    schema.channels[0].kind = ChannelKind::AlignmentPad;
    EXPECT_FALSE(ValidatePoseSchema(schema).IsValid());
    PoseSchema read;
    EXPECT_EQ(ParsePoseSchema(R"({"schemaVersion":1,"id":"x","rootJoint":"Hips","channels":[{"id":"v","kind":"alignmentPad"}]})", read).code,
              SchemaCode::OutOfRange);
}

TEST(PoseDriveAlignmentPad, PaddingCountsTowardTheDimensionLimit) {
    PoseSchema schema;
    schema.id = "full";
    schema.rootJoint = "Hips";
    for (int i = 0; i < 40; ++i) {
        FeatureChannel channel = Channel("rot" + std::to_string(i), ChannelKind::JointRotation);   // 6 values each: 240
        channel.alignTo = 16U;   // each one is moved to a multiple of 16: 16 per channel, then 6
        schema.channels.push_back(channel);
    }
    CompiledSchema compiled;
    EXPECT_EQ(CompilePoseSchema(schema, compiled).code, SchemaCode::TooManyDimensions);
}

// In a database -------------------------------------------------------------------------------------------------

std::shared_ptr<PlainClip> WalkClip(const std::string& id, const float speed) {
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

TEST(PoseDriveAlignmentPad, ARowHoldsZerosWherePaddedAndTheLibraryFindsTheChannelsWhereTheyAre) {
    SKIP_WITHOUT_RUST();
    PoseSchema schema;
    schema.id = "padded";
    schema.rootJoint = "Hips";
    schema.sampleRate = 30.0F;
    FeatureChannel velocity = Channel("velocity", ChannelKind::RootVelocity, 2.0F);
    FeatureChannel path = Channel("path", ChannelKind::TrajectoryPosition);
    path.offsetsSeconds = {1.0F};
    path.alignTo = 4U;   // velocity takes 0..2, a pad takes 3, the path is at 4 and 5
    schema.channels = {velocity, path};
    schema.groups = {ChannelGroup{"all", 0.5F, {"velocity", "path"}}};

    const auto slow = WalkClip("slow", 0.5F);
    const auto fast = WalkClip("fast", 2.0F);
    const std::vector<BuildClip> clips{BuildClip{slow.get(), true, 0U, {}, false, {}}, BuildClip{fast.get(), true, 0U, {}, false, {}}};
    BuildOptions options;
    options.index = IndexChoice::Linear;
    auto database = std::make_shared<PoseDatabase>();
    const BuildResult built = BuildPoseDatabase(schema, clips, options, *database);
    ASSERT_TRUE(built.IsOk()) << static_cast<int>(built.code) << " " << built.message;
    ASSERT_EQ(database->Dimensions(), 6U);
    EXPECT_FLOAT_EQ(database->Dimension(0).weight, 1.0F);   // 2 * 0.5
    EXPECT_FLOAT_EQ(database->Dimension(3).weight, 0.0F);
    EXPECT_FLOAT_EQ(database->Dimension(4).weight, 0.5F);
    std::vector<float> row(6U);
    ASSERT_TRUE(database->ReadRow(0U, row));
    EXPECT_FLOAT_EQ(row[3], 0.0F) << "the pad never moves a distance";

    PoseDatabaseLibrary library;
    const std::vector<LibraryClip> bindings{{"slow", 7U, {}}, {"fast", 8U, {}}};
    ASSERT_TRUE(library.Add("padded", database, bindings).IsOk());
    const auto entry = library.Find("padded");
    ASSERT_NE(entry, nullptr);
    ASSERT_EQ(entry->spans.size(), 2U);
    EXPECT_EQ(entry->spans[0].channelId, "velocity");
    EXPECT_EQ(entry->spans[0].firstDimension, 0U);
    EXPECT_EQ(entry->spans[1].channelId, "path");
    EXPECT_EQ(entry->spans[1].firstDimension, 4U);
    EXPECT_EQ(entry->spans[1].dimensions, 2U);
}

} // namespace
} // namespace AE::PoseDrive
