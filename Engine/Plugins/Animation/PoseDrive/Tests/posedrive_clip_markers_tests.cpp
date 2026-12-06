// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_clip_markers.h"

#include "posedrive_build_key.h"
#include "posedrive_test_clip.h"

#include <cmath>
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

/// Three seconds of the Hips walking along +z, with a foot strike at 1 s and at 2 s and a "weight" curve that rises
/// from 0 to 3 over the clip.
PlainClip MarkedClip() {
    PlainClip clip;
    clip.clipId = "marked";
    clip.durationSeconds = 3.0;
    clip.conformed = true;
    clip.rest = {Testing::RestBone{"Hips", -1, {0.0F, 1.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}};
    const LocalTransform start{{0.0F, 1.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}};
    const LocalTransform end{{0.0F, 1.0F, 3.0F}, {}, {1.0F, 1.0F, 1.0F}};
    clip.bones = {Testing::Track{"Hips", {{0.0, start}, {3.0, end}}}};
    clip.markers = {ClipMarker{"strike", 2.0}, ClipMarker{"strike", 1.0}, ClipMarker{"other", 0.5}};
    clip.curves = {ClipCurve{"weight", {CurveKey{0.0, 0.0F}, CurveKey{3.0, 3.0F}}}};
    return clip;
}

PoseSchema MarkerSchema(const ChannelKind kind, const std::string& signal, const float horizon = 1.0F) {
    PoseSchema schema;
    schema.id = "markers";
    schema.sampleRate = 10.0F;
    schema.rootJoint = "Hips";
    FeatureChannel channel;
    channel.id = "signal";
    channel.kind = kind;
    channel.signal = signal;
    channel.horizon = kind == ChannelKind::TimeToMarker ? horizon : 0.0F;
    schema.channels = {channel};
    return schema;
}

TEST(PoseDriveClipMarkersTest, SecondsToTheNextMarkerOfAnId) {
    const std::vector<ClipMarker> markers{{"strike", 2.0}, {"strike", 1.0}, {"other", 0.5}};
    EXPECT_NEAR(SecondsToMarker(markers, "strike", 0.0, false, 3.0), 1.0, 1.0e-12);
    EXPECT_NEAR(SecondsToMarker(markers, "strike", 1.0, false, 3.0), 0.0, 1.0e-12);
    EXPECT_NEAR(SecondsToMarker(markers, "strike", 1.25, false, 3.0), 0.75, 1.0e-12);
    EXPECT_LT(SecondsToMarker(markers, "strike", 2.5, false, 3.0), 0.0) << "an open clip has none after its last";
    EXPECT_LT(SecondsToMarker(markers, "nothing", 0.0, true, 3.0), 0.0);
    // A looping clip wraps to the first marker of the next pass: 2.5 -> 3.0 -> 1.0 of the next pass = 1.5 s.
    EXPECT_NEAR(SecondsToMarker(markers, "strike", 2.5, true, 3.0), 1.5, 1.0e-12);
}

TEST(PoseDriveClipMarkersTest, ACurveInterpolatesHoldsAndWraps) {
    const ClipCurve curve{"c", {CurveKey{1.0, 2.0F}, CurveKey{3.0, 6.0F}}};
    std::string problem;
    ASSERT_TRUE(ValidateCurve(curve, problem)) << problem;
    EXPECT_FLOAT_EQ(CurveValueAt(curve, 0.0, false, 4.0), 2.0F);
    EXPECT_FLOAT_EQ(CurveValueAt(curve, 2.0, false, 4.0), 4.0F);
    EXPECT_FLOAT_EQ(CurveValueAt(curve, 9.0, false, 4.0), 6.0F);
    EXPECT_FLOAT_EQ(CurveValueAt(curve, 6.0, true, 4.0), 4.0F) << "6 s wraps to 2 s";
    EXPECT_FALSE(ValidateCurve(ClipCurve{"empty", {}}, problem));
    EXPECT_FALSE(ValidateCurve(ClipCurve{"order", {CurveKey{1.0, 0.0F}, CurveKey{1.0, 1.0F}}}, problem));
    EXPECT_FALSE(ValidateCurve(ClipCurve{"nan", {CurveKey{0.0, std::nanf("")}}}, problem));
}

TEST(PoseDriveClipMarkersTest, TheSchemaValidatesAndRoundTripsTheSignalFields) {
    PoseSchema schema = MarkerSchema(ChannelKind::TimeToMarker, "strike", 0.5F);
    EXPECT_TRUE(ValidatePoseSchema(schema).IsValid());
    PoseSchema back;
    ASSERT_TRUE(ParsePoseSchema(SerializePoseSchema(schema), back).IsValid());
    EXPECT_EQ(back.channels[0].signal, "strike");
    EXPECT_EQ(back.channels[0].horizon, 0.5F);
    EXPECT_EQ(back, schema);

    PoseSchema noSignal = schema;
    noSignal.channels[0].signal.clear();
    EXPECT_EQ(ValidatePoseSchema(noSignal).code, SchemaCode::InvalidIdentifier);
    PoseSchema noHorizon = schema;
    noHorizon.channels[0].horizon = 0.0F;
    EXPECT_EQ(ValidatePoseSchema(noHorizon).code, SchemaCode::OutOfRange);
    PoseSchema far = schema;
    far.channels[0].horizon = 11.0F;
    EXPECT_EQ(ValidatePoseSchema(far).code, SchemaCode::OutOfRange);
    PoseSchema curveWithHorizon = MarkerSchema(ChannelKind::CurveValue, "weight");
    curveWithHorizon.channels[0].horizon = 1.0F;
    EXPECT_EQ(ValidatePoseSchema(curveWithHorizon).code, SchemaCode::OutOfRange);
    PoseSchema strayName = MarkerSchema(ChannelKind::ClipTime, "");
    strayName.channels[0].signal = "x";
    EXPECT_EQ(ValidatePoseSchema(strayName).code, SchemaCode::InvalidIdentifier);
}

TEST(PoseDriveClipMarkersTest, SeriesAreSharedAndTheHashFollowsTheirNames) {
    PoseSchema schema = MarkerSchema(ChannelKind::TimeToMarker, "strike");
    FeatureChannel again = schema.channels[0];
    again.id = "again";
    again.offsetsSeconds = {0.0F, 0.5F};
    schema.channels.push_back(again);
    CompiledSchema compiled;
    ASSERT_TRUE(CompilePoseSchema(schema, compiled).IsValid());
    ASSERT_EQ(compiled.signals.size(), 1U) << "the same marker and horizon is one series";
    EXPECT_EQ(compiled.dimensions, 3U);
    for (const FeatureBlock& block : compiled.blocks) {
        EXPECT_EQ(block.jointIndex, 0U);
    }
    CompiledSchema other;
    ASSERT_TRUE(CompilePoseSchema(MarkerSchema(ChannelKind::TimeToMarker, "liftoff"), other).IsValid());
    CompiledSchema same;
    ASSERT_TRUE(CompilePoseSchema(MarkerSchema(ChannelKind::TimeToMarker, "strike"), same).IsValid());
    EXPECT_NE(same.layoutHash, other.layoutHash);
    CompiledSchema wider;
    ASSERT_TRUE(CompilePoseSchema(MarkerSchema(ChannelKind::TimeToMarker, "strike", 2.0F), wider).IsValid());
    EXPECT_NE(same.layoutHash, wider.layoutHash);
}

TEST(PoseDriveClipMarkersTest, TheSeriesHoldTheTimeToGoAndTheCurveValue) {
    const PlainClip clip = MarkedClip();
    CompiledSchema compiled;
    ASSERT_TRUE(CompilePoseSchema(MarkerSchema(ChannelKind::TimeToMarker, "strike", 2.0F), compiled).IsValid());
    std::vector<float> values;
    std::string problem;
    ASSERT_TRUE(ComputeSignals(clip, compiled, 10.0F, false, 31U, 1.0, values, problem)) << problem;
    ASSERT_EQ(values.size(), 31U);
    EXPECT_NEAR(values[0], 0.5F, 1.0e-5F) << "1 s to go over a 2 s horizon";
    EXPECT_NEAR(values[5], 0.25F, 1.0e-5F);
    EXPECT_NEAR(values[10], 0.0F, 1.0e-5F) << "on the marker";
    EXPECT_NEAR(values[15], 0.25F, 1.0e-5F) << "0.5 s to the next one";
    EXPECT_NEAR(values[25], 1.0F, 1.0e-5F) << "none ahead in an open clip";

    // A copy played twice as fast: its own time runs out in half the seconds.
    ASSERT_TRUE(ComputeSignals(clip, compiled, 10.0F, false, 16U, 2.0, values, problem)) << problem;
    EXPECT_NEAR(values[0], 0.25F, 1.0e-5F) << "0.5 s of its own time to go";

    CompiledSchema curve;
    ASSERT_TRUE(CompilePoseSchema(MarkerSchema(ChannelKind::CurveValue, "weight"), curve).IsValid());
    ASSERT_TRUE(ComputeSignals(clip, curve, 10.0F, false, 31U, 1.0, values, problem)) << problem;
    EXPECT_NEAR(values[10], 1.0F, 1.0e-5F);
    EXPECT_NEAR(values[30], 3.0F, 1.0e-5F);

    CompiledSchema missing;
    ASSERT_TRUE(CompilePoseSchema(MarkerSchema(ChannelKind::CurveValue, "speed"), missing).IsValid());
    EXPECT_FALSE(ComputeSignals(clip, missing, 10.0F, false, 31U, 1.0, values, problem));
    EXPECT_NE(problem.find("speed"), std::string::npos);

    CompiledSchema none;
    ASSERT_TRUE(CompilePoseSchema(MarkerSchema(ChannelKind::TimeToMarker, "absent"), none).IsValid());
    ASSERT_TRUE(ComputeSignals(clip, none, 10.0F, true, 30U, 1.0, values, problem));
    for (const float value : values) {
        EXPECT_EQ(value, 1.0F) << "a clip without the marker never has one ahead";
    }
}

TEST(PoseDriveClipMarkersTest, ABuiltDatabaseCountsDownToTheMarker) {
    SKIP_WITHOUT_RUST();
    const PlainClip clip = MarkedClip();
    BuildOptions options;
    options.index = IndexChoice::Linear;
    const std::vector<BuildClip> clips{BuildClip{&clip, false, 0U, {}}};
    PoseDatabase database;
    const BuildResult built = BuildPoseDatabase(MarkerSchema(ChannelKind::TimeToMarker, "strike", 2.0F), clips, options, database);
    ASSERT_TRUE(built.IsOk()) << built.message;
    // The stored value is the normalized one, so look at its order: down from the start to the marker, up again after.
    std::vector<float> at(database.SampleCount());
    std::vector<float> row(database.Dimensions());
    for (std::uint32_t i = 0U; i < database.SampleCount(); ++i) {
        ASSERT_TRUE(database.ReadRow(i, row));
        at[i] = row[0];
    }
    EXPECT_GT(at[0], at[5]);
    EXPECT_GT(at[5], at[10]);
    EXPECT_LT(at[10], at[15]);
    EXPECT_LT(at[20], at[15]) << "the second marker";

    // The database's key follows the markers.
    PlainClip moved = MarkedClip();
    moved.markers = {ClipMarker{"strike", 2.5}, ClipMarker{"strike", 1.0}};
    const BuildKeyResult key = ComputeBuildKey(MarkerSchema(ChannelKind::TimeToMarker, "strike", 2.0F), options, clips);
    const std::vector<BuildClip> movedClips{BuildClip{&moved, false, 0U, {}}};
    const BuildKeyResult other = ComputeBuildKey(MarkerSchema(ChannelKind::TimeToMarker, "strike", 2.0F), options, movedClips);
    ASSERT_TRUE(key.ok && other.ok);
    EXPECT_EQ(key.key, database.BuildKey());
    EXPECT_NE(key.key, other.key);
}

TEST(PoseDriveClipMarkersTest, ACurveTheClipLacksFailsTheBuildWithItsName) {
    SKIP_WITHOUT_RUST();
    const PlainClip clip = MarkedClip();
    BuildOptions options;
    options.index = IndexChoice::Linear;
    const std::vector<BuildClip> clips{BuildClip{&clip, false, 0U, {}}};
    PoseDatabase database;
    const BuildResult built = BuildPoseDatabase(MarkerSchema(ChannelKind::CurveValue, "speed"), clips, options, database);
    EXPECT_EQ(built.code, BuildCode::InvalidClip);
    EXPECT_NE(built.message.find("speed"), std::string::npos);
    EXPECT_TRUE(BuildPoseDatabase(MarkerSchema(ChannelKind::CurveValue, "weight"), clips, options, database).IsOk());
}

} // namespace
} // namespace AE::PoseDrive
