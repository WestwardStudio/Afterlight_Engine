// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "animation_clip_compression.h"
#include "binary_buffer.h"
#include "mesh_asset.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <zlib.h>

namespace AE::Asset {
namespace {
using namespace Utilities;
using Bytes = std::vector<std::byte>;

// ACB, version, total bytes, conformed, duration, six counts, length-prefixed id.
// Fixed-width little-endian fields, never an ABI struct. A CRC covers all preceding bytes.
constexpr std::uint32_t kMagic = 0x00424341U;
constexpr std::uint32_t kVersion = 1;
constexpr std::size_t kFullKeyBytes = 48;
constexpr std::size_t kRotationKeyBytes = 24;

std::uint32_t Checksum(const Bytes& data, std::size_t length) {
    return static_cast<std::uint32_t>(crc32(0, reinterpret_cast<const Bytef*>(data.data()),
                                            static_cast<uInt>(length)));
}

void Count(Bytes& bytes, std::size_t n) {
    AppendUint32Le(bytes, static_cast<std::uint32_t>(n));
}

void Time(Bytes& bytes, double t) {
    AppendUint64Le(bytes, std::bit_cast<std::uint64_t>(t));
}

void Name(Bytes& bytes, const std::string& name) {
    Count(bytes, name.size());
    AppendBytes(bytes, name.data(), name.size());
}

void Vector(Bytes& bytes, const Math::Vector3& v) {
    AppendFloatLe(bytes, v.x);
    AppendFloatLe(bytes, v.y);
    AppendFloatLe(bytes, v.z);
}

void Rotation(Bytes& bytes, const Math::Quaternion& q) {
    AppendFloatLe(bytes, q.x);
    AppendFloatLe(bytes, q.y);
    AppendFloatLe(bytes, q.z);
    AppendFloatLe(bytes, q.w);
}

void Pose(Bytes& bytes, const AnimationAssetPose& pose) {
    Vector(bytes, pose.position);
    Rotation(bytes, pose.rotation);
    Vector(bytes, pose.scale);
}

bool WriteKeys(Bytes& bytes, const std::vector<AnimationAssetSample>& keys, bool rotationOnly) {
    const auto stride = rotationOnly ? kRotationKeyBytes : kFullKeyBytes;
    if (bytes.size() > kMaximumAnimationAssetPayloadBytes ||
        keys.size() > (kMaximumAnimationAssetPayloadBytes - bytes.size()) / stride) return false;
    if (rotationOnly) {
        Vector(bytes, keys.front().pose.position);
        Vector(bytes, keys.front().pose.scale);
    }
    for (const auto& key : keys) {
        Time(bytes, key.timeSeconds);
        if (rotationOnly) Rotation(bytes, key.pose.rotation);
        else Pose(bytes, key.pose);
    }
    return true;
}

class Reader final {
public:
    explicit Reader(const Bytes& bytes) : data(bytes) {}
    bool U32(std::uint32_t& value) { return ReadUint32LeFromBuffer(data, at, value); }
    bool F32(float& value) { return ReadFloatLeFromBuffer(data, at, value); }
    bool F64(double& value) {
        std::uint64_t bits;
        if (!ReadUint64LeFromBuffer(data, at, bits)) return false;
        value = std::bit_cast<double>(bits);
        return std::isfinite(value);
    }
    bool Size(std::size_t& size, std::size_t maximum) {
        std::uint32_t n;
        if (!U32(n) || n > maximum) return false;
        size = n;
        return true;
    }
    bool String(std::string& name) {
        std::size_t length;
        if (!Size(length, kMaximumAnimationAssetIdentifierBytes) || length == 0 ||
            length > data.size() - at) return false;
        name.assign(reinterpret_cast<const char*>(data.data() + at), length);
        at += length;
        return !name.contains('\0');
    }
    bool Vec(Math::Vector3& v) { return F32(v.x) && F32(v.y) && F32(v.z); }
    bool Quat(Math::Quaternion& q) { return F32(q.x) && F32(q.y) && F32(q.z) && F32(q.w); }
    bool Full(AnimationAssetPose& pose) { return Vec(pose.position) && Quat(pose.rotation) && Vec(pose.scale); }

    bool Header(std::size_t total, AnimationClipSummary& s) {
        std::uint32_t magic, version, size, flags;
        if (total > kMaximumAnimationAssetPayloadBytes || !U32(magic) || magic != kMagic ||
            !U32(version) || version != kVersion || !U32(size) || size != total ||
            !U32(flags) || flags > 1 || !F64(s.durationSeconds) || s.durationSeconds <= 0 ||
            !Size(s.objectSampleCount, kMaximumAnimationAssetSamples) ||
            !Size(s.eventCount, kMaximumAnimationAssetEvents) ||
            !Size(s.boneTrackCount, kMaximumAnimationAssetBoneTracks) ||
            !Size(s.objectTrackCount, kMaximumAnimationAssetBones) ||
            !Size(s.restBoneCount, kMaximumAnimationAssetBones) ||
            !Size(s.morphTrackCount, kMaximumAnimationAssetMorphTracks) || !String(s.clipId)) return false;
        const auto minimum = at + s.objectSampleCount * kFullKeyBytes + s.eventCount * 13 +
            (s.boneTrackCount + s.objectTrackCount) * 13 + s.restBoneCount * 49 +
            s.morphTrackCount * 21 + 4;
        if (minimum > total || !(s.objectSampleCount || s.boneTrackCount || s.objectTrackCount ||
                                 s.morphTrackCount)) return false;
        s.conformed = flags != 0;
        s.hasRest = s.restBoneCount != 0;
        s.hasBones = s.boneTrackCount != 0;
        s.valid = true;
        return true;
    }

    bool Keys(std::vector<AnimationAssetSample>& keys, std::size_t count, bool rotationOnly) {
        AnimationAssetPose common;
        if (rotationOnly && (count < 2 || !Vec(common.position) || !Vec(common.scale))) return false;
        if (count > (data.size() - at) / (rotationOnly ? kRotationKeyBytes : kFullKeyBytes)) return false;
        keys.resize(count);
        for (auto& key : keys) {
            if (!F64(key.timeSeconds)) return false;
            if (rotationOnly) {
                key.pose = common;
                if (!Quat(key.pose.rotation)) return false;
            } else if (!Full(key.pose)) return false;
        }
        return true;
    }

    bool Tracks(std::vector<AnimationAssetBoneTrack>& tracks, std::size_t n) {
        tracks.resize(n);
        for (auto& track : tracks) {
            std::size_t count;
            std::uint32_t mode;
            if (!String(track.bone) || !Size(count, kMaximumAnimationAssetSamples) ||
                !U32(mode) || mode > 1 || !Keys(track.samples, count, mode == 1)) return false;
        }
        return true;
    }

    bool Morph(AnimationAssetMorphTrack& track) {
        std::size_t count, width;
        if (!String(track.node) || !Size(count, kMaximumAnimationAssetSamples) || count == 0 ||
            !Size(width, kMaximumMeshMorphTargets) || count > (data.size() - at) / (8 + 4 * width))
            return false;
        track.samples.resize(count);
        for (auto& key : track.samples) {
            if (!F64(key.timeSeconds)) return false;
            key.weights.resize(width);
            for (auto& weight : key.weights) if (!F32(weight)) return false;
        }
        return true;
    }

    const Bytes& data;
    std::size_t at = 0;
};
} // namespace

bool IsCookedAnimationPayload(std::span<const std::byte> data) noexcept {
    return data.size() >= 4 && std::memcmp(data.data(), "ACB\0", 4) == 0;
}

AnimationClipSummary InspectCookedAnimationHeader(std::span<const std::byte> prefix, std::size_t total) {
    const auto head = prefix.first(std::min(prefix.size(), kCookedAnimationHeaderLimit));
    const Bytes bytes(head.begin(), head.end());
    AnimationClipSummary summary;
    if (!Reader(bytes).Header(total, summary)) return {};
    return summary;
}

bool SerializeCookedAnimationClipPayload(const AnimationClipAsset& clip, Bytes& out) {
    if (!IsAnimationClipAssetValid(clip) || clip.clipId.contains('\0')) return false;
    if (HasAnimationRotationKeys(clip)) return SerializeCookedAnimationClipPayload(ExpandAnimationRotationKeys(clip), out);
    Bytes bytes;
    AppendUint32Le(bytes, kMagic);
    AppendUint32Le(bytes, kVersion);
    AppendUint32Le(bytes, 0);
    AppendUint32Le(bytes, clip.conformed ? 1 : 0);
    Time(bytes, clip.durationSeconds);
    Count(bytes, clip.samples.size());
    Count(bytes, clip.events.size());
    Count(bytes, clip.bones.size());
    Count(bytes, clip.objects.size());
    Count(bytes, clip.rest.size());
    Count(bytes, clip.morphWeights.size());
    Name(bytes, clip.clipId);
    if (!WriteKeys(bytes, clip.samples, false)) return false;
    for (const auto& event : clip.events) {
        Time(bytes, event.timeSeconds);
        Name(bytes, event.eventId);
    }
    for (const auto* tracks : {&clip.bones, &clip.objects}) {
        for (const auto& track : *tracks) {
            Name(bytes, track.bone);
            Count(bytes, track.samples.size());
            const bool compact = HasConstantPositionAndScale(track.samples);
            AppendUint32Le(bytes, compact ? 1 : 0);
            if (!WriteKeys(bytes, track.samples, compact)) return false;
        }
    }
    for (const auto& bone : clip.rest) {
        Name(bytes, bone.bone);
        AppendUint32Le(bytes, std::bit_cast<std::uint32_t>(bone.parent));
        Pose(bytes, {bone.position, bone.rotation, bone.scale});
    }
    for (const auto& track : clip.morphWeights) {
        Name(bytes, track.node);
        Count(bytes, track.samples.size());
        Count(bytes, track.samples.front().weights.size());
        for (const auto& key : track.samples) {
            Time(bytes, key.timeSeconds);
            for (const auto weight : key.weights) AppendFloatLe(bytes, weight);
            if (bytes.size() > kMaximumAnimationAssetPayloadBytes) return false;
        }
    }
    if (bytes.size() + 4 > kMaximumAnimationAssetPayloadBytes) return false;
    const auto size = static_cast<std::uint32_t>(bytes.size() + 4);
    for (unsigned i = 0; i < 4; ++i) bytes[8 + i] = static_cast<std::byte>((size >> (8 * i)) & 255U);
    AppendUint32Le(bytes, Checksum(bytes, bytes.size()));
    out = std::move(bytes);
    return true;
}

bool ParseCookedAnimationClipPayload(const Bytes& bytes, AnimationClipAsset& out) {
    Reader r(bytes);
    AnimationClipSummary s;
    if (!r.Header(bytes.size(), s)) return false;
    std::size_t crcAt = bytes.size() - 4;
    std::uint32_t crc;
    if (!ReadUint32LeFromBuffer(bytes, crcAt, crc) || Checksum(bytes, bytes.size() - 4) != crc) return false;
    AnimationClipAsset clip;
    clip.clipId = std::move(s.clipId);
    clip.durationSeconds = s.durationSeconds;
    clip.conformed = s.conformed;
    if (!r.Keys(clip.samples, s.objectSampleCount, false)) return false;
    clip.events.resize(s.eventCount);
    for (auto& event : clip.events)
        if (!r.F64(event.timeSeconds) || !r.String(event.eventId)) return false;
    if (!r.Tracks(clip.bones, s.boneTrackCount) || !r.Tracks(clip.objects, s.objectTrackCount)) return false;
    clip.rest.resize(s.restBoneCount);
    for (auto& bone : clip.rest) {
        std::uint32_t parent;
        if (!r.String(bone.bone) || !r.U32(parent) || !r.Vec(bone.position) ||
            !r.Quat(bone.rotation) || !r.Vec(bone.scale)) return false;
        bone.parent = std::bit_cast<std::int32_t>(parent);
    }
    clip.morphWeights.resize(s.morphTrackCount);
    for (auto& track : clip.morphWeights) if (!r.Morph(track)) return false;
    if (r.at != bytes.size() - 4 || !IsAnimationClipAssetValid(clip)) return false;
    out = std::move(clip);
    return true;
}
} // namespace AE::Asset
