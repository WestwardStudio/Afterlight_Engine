// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_math.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace AE::PoseDrive {

// A pose schema says WHAT a pose database stores for each sample: which joints, which motion quantities and which
// trajectory points, how much each counts, and which tags a sample may carry. It is a data file; nothing about
// bones, animations or movement kinds is written in code. A database is built from a schema and stays tied to it
// (the layout hash), so a query built from the same schema is comparable with every row.
//
// Joint names are looked up in each clip's own rest skeleton when a database is built, so a schema works for any
// skeleton that has those joints; the engine's Humanoid is the one the shipped content uses.

enum class ChannelKind : std::uint8_t {
    /// A joint's position relative to the root, in the root's frame (3 values).
    JointPosition = 0,
    /// A joint's velocity in the root's frame, metres per second (3 values).
    JointVelocity,
    /// The root's velocity in its own frame, metres per second (3 values).
    RootVelocity,
    /// Where the root is on the ground at an offset in time, in the current root frame (2 values).
    TrajectoryPosition,
    /// Which way the root faces at an offset in time, in the current root frame (2 values).
    TrajectoryFacing,
    /// Which way the root faces at an offset in time, as one signed angle from the current facing in radians (1 value,
    /// positive to the right; wraps at half a turn, so it suits turns and not a full circle).
    FacingAngle,
    /// Seconds from the start of the clip to the sample at the offset (1 value; a looping clip wraps).
    ClipTime,
    /// The distance in metres between `joint` and `otherJoint` at an offset in time (1 value).
    JointDistance,
    /// A joint's orientation in the root's frame: its local X and Y axes as two unit vectors (6 values, no wrap-around).
    JointRotation,
    /// A joint's acceleration in the root's frame, metres per second squared (3 values).
    JointAcceleration,
    /// A joint's angular velocity (axis times radians per second) in the root's frame (3 values).
    AngularVelocity,
    /// How much `joint` is on the ground: 1 at the lowest height the joint reaches in the clip, falling to 0 at `height`
    /// metres above it (1 value). The ground is the joint's own lowest point, so no ground level is assumed.
    FootContact,
    /// The phase of a stride from two feet, `joint` and `otherJoint`: how far the first is ahead of the second along
    /// the heading and how fast that changes, each over its largest magnitude in the clip (2 values; for a steady
    /// stride the sine and cosine of the phase).
    GaitPhase,
    /// Seconds until the next clip marker named `signal` (1 value), at most `horizon` and divided by it, so 1 means no
    /// such marker within the horizon. A looping clip wraps; a clip without the marker always gives 1.
    TimeToMarker,
    /// The value of the clip curve named `signal` at the offset (1 value). A clip that lacks the curve is refused.
    CurveValue,
    /// Filler, never named by a schema: one dimension that always holds 0, which `CompilePoseSchema` inserts where a
    /// channel's `alignTo` asks for the channel to start on an aligned dimension (1 value).
    AlignmentPad,
};

inline constexpr std::uint32_t kSchemaVersion = 1U;
inline constexpr std::size_t kMaximumChannels = 64U;
inline constexpr std::size_t kMaximumOffsetsPerChannel = 16U;
inline constexpr std::size_t kMaximumTags = 32U;
inline constexpr std::size_t kMaximumSchemaFileBytes = 256U * 1024U;
inline constexpr std::size_t kMaximumNameBytes = 128U;
inline constexpr std::uint32_t kMaximumFeatureDimensions = 256U;
inline constexpr float kMaximumChannelWeight = 100.0F;
inline constexpr float kMaximumContactHeight = 2.0F;
inline constexpr float kMaximumMarkerHorizon = 10.0F;
inline constexpr std::size_t kMaximumGroups = 32U;
/// The largest `alignTo` a channel may ask for (a power of two: 1, 2, 4, 8 or 16).
inline constexpr std::uint32_t kMaximumAlignment = 16U;
inline constexpr float kMaximumOffsetSeconds = 10.0F;
inline constexpr float kMinimumSampleRate = 1.0F;
inline constexpr float kMaximumSampleRate = 240.0F;

struct FeatureChannel final {
    std::string id;
    ChannelKind kind = ChannelKind::JointPosition;
    /// The joint a JointPosition / JointVelocity channel reads. Empty for the other kinds.
    std::string joint;
    /// When to read it, in seconds from the sample (negative is the past). One block is made per offset.
    std::vector<float> offsetsSeconds{0.0F};
    /// How much this channel counts in a distance, relative to the others.
    float weight = 1.0F;
    /// The second joint of a JointDistance or GaitPhase channel. Empty for the other kinds.
    std::string otherJoint;
    /// The contact height of a FootContact channel, in metres (above 0 and at most 2). 0 for the other kinds.
    float height = 0.0F;
    /// The marker id of a TimeToMarker channel or the curve name of a CurveValue channel. Empty for the other kinds.
    std::string signal;
    /// The look-ahead of a TimeToMarker channel in seconds (above 0 and at most 10). 0 for the other kinds.
    float horizon = 0.0F;
    /// The channel starts on a dimension that is a multiple of this (1, 2, 4, 8 or 16): zero dimensions are put in front
    /// of it as needed. 1 means no padding. The padding counts toward the dimension limit and never changes a distance.
    std::uint32_t alignTo = 1U;

    [[nodiscard]] bool operator==(const FeatureChannel&) const noexcept = default;
};

/// Channels that share one weight: the weight of a group multiplies the weight of each of its channels, so a whole set
/// (every foot channel, say) is turned up or down with one number. A channel is in at most one group.
struct ChannelGroup final {
    std::string id;
    float weight = 1.0F;
    /// Ids of the channels it holds (one to `kMaximumChannels`).
    std::vector<std::string> channels;

    [[nodiscard]] bool operator==(const ChannelGroup&) const noexcept = default;
};

struct PoseSchema final {
    std::uint32_t schemaVersion = kSchemaVersion;
    std::string id;
    /// Samples per second the database is built at.
    float sampleRate = 30.0F;
    /// The joint the character's ground position and facing are taken from.
    std::string rootJoint;
    /// The root joint's own axis that points where the character faces (normalized on load).
    Math::Vector3 forwardAxis{0.0F, 0.0F, 1.0F};
    /// Names of the tags a sample may carry; a sample's tag mask has bit `i` set for `tags[i]`.
    std::vector<std::string> tags;
    std::vector<FeatureChannel> channels;
    /// Optional shared weights; empty for a schema that has none.
    std::vector<ChannelGroup> groups;

    [[nodiscard]] bool operator==(const PoseSchema&) const noexcept = default;
};

enum class SchemaCode : std::uint8_t {
    Valid = 0,
    FileNotFound,
    FileTooLarge,
    ParseError,
    UnsupportedSchema,
    MissingField,
    WrongType,
    OutOfRange,
    UnknownField,
    InvalidIdentifier,
    DuplicateName,
    OffsetNotOnSamplePeriod,
    TooManyDimensions,
};

struct SchemaResult final {
    SchemaCode code = SchemaCode::ParseError;
    /// Where the problem is, for example "channels[2].offsets". Empty when valid.
    std::string field;
    std::string message;

    [[nodiscard]] bool IsValid() const noexcept {
        return code == SchemaCode::Valid;
    }
};

/// One quantity read at one sample offset: a schema channel expanded for a concrete sample rate.
struct FeatureBlock final {
    ChannelKind kind = ChannelKind::JointPosition;
    /// Index into `CompiledSchema::joints` for joint channels; 0 otherwise.
    std::uint32_t jointIndex = 0U;
    std::int32_t offsetSamples = 0;
    float weight = 1.0F;
    /// Index of the second joint of a JointDistance or GaitPhase block; 0 otherwise.
    std::uint32_t otherJointIndex = 0U;
    /// The height of a FootContact block; 0 otherwise.
    float parameter = 0.0F;
    /// Index into the schema's channels of the channel this block belongs to; -1 for an alignment pad. Not part of the
    /// layout hash: where a block sits is what the hash covers.
    std::int32_t channelIndex = -1;

    [[nodiscard]] bool operator==(const FeatureBlock&) const noexcept = default;
};

/// A per-sample series a clip must supply: the time to a marker, or a curve's value.
struct SignalSpec final {
    ChannelKind kind = ChannelKind::TimeToMarker;
    std::string name;
    /// The horizon of a time-to-marker series; 0 for a curve.
    float horizon = 0.0F;

    [[nodiscard]] bool operator==(const SignalSpec&) const noexcept = default;
};

/// A schema resolved to what extraction needs. Built by `CompilePoseSchema`.
struct CompiledSchema final {
    /// The joints the channels read, each once, in order of first use.
    std::vector<std::string> joints;
    std::vector<FeatureBlock> blocks;
    /// The length of one feature row.
    std::uint32_t dimensions = 0U;
    /// A hash of everything that decides what a row means (rate, root, axis, joints, blocks). Two databases or a
    /// query and a database are comparable only when it matches.
    std::uint64_t layoutHash = 0U;
    /// The series the time-to-marker and curve blocks read, each once; such a block's `jointIndex` indexes this list.
    std::vector<SignalSpec> signals;
};

/// The number of values a channel of this kind produces per offset.
[[nodiscard]] std::uint32_t ChannelKindDimensions(ChannelKind kind) noexcept;
[[nodiscard]] std::string_view ChannelKindName(ChannelKind kind) noexcept;
/// Whether the kind names a joint.
[[nodiscard]] bool ChannelKindUsesJoint(ChannelKind kind) noexcept;
/// Whether the kind reads the joints' orientations (the clip has to supply them).
[[nodiscard]] bool ChannelKindReadsOrientation(ChannelKind kind) noexcept;
/// Whether the kind names a second joint (distance, gait phase).
[[nodiscard]] bool ChannelKindUsesOtherJoint(ChannelKind kind) noexcept;
/// Whether the kind reads a clip marker or curve named by `FeatureChannel::signal`.
[[nodiscard]] bool ChannelKindUsesSignal(ChannelKind kind) noexcept;

/// Checks a schema built in code with the same rules the parser applies.
[[nodiscard]] SchemaResult ValidatePoseSchema(const PoseSchema& schema);

/// Parses and validates JSON text. `outSchema` is written only on success; unknown fields are refused.
[[nodiscard]] SchemaResult ParsePoseSchema(std::string_view jsonText, PoseSchema& outSchema);
[[nodiscard]] SchemaResult LoadPoseSchema(const std::filesystem::path& path, PoseSchema& outSchema);

/// The JSON text `ParsePoseSchema` reads back into an equal schema. Used to keep the schema inside a built database.
[[nodiscard]] std::string SerializePoseSchema(const PoseSchema& schema);

/// Validates `schema` and expands it. `outCompiled` is written only on success.
[[nodiscard]] SchemaResult CompilePoseSchema(const PoseSchema& schema, CompiledSchema& outCompiled);

} // namespace AE::PoseDrive
