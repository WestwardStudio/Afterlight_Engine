// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_editor_io.h"

#include "ae_plugin.hpp"
#include "animation_clip_asset.h"
#include "posedrive_ae_clip.h"

namespace AE::PoseDrive {

DocumentIo MakeEditorIo() {
    DocumentIo io;
    io.read = [](const std::string& path, const std::uint32_t kind) { return ae::ReadAssetFile(path, kind); };
    io.write = [](const std::string& path, const std::uint32_t kind, const std::string& payload) {
        return ae::WriteAssetFile(path, kind, payload);
    };
    io.resolve = [](const AssetId guid) { return ae::ResolveGuid(guid); };
    io.loadClip = [](const std::string& path) { return LoadPoseClip(path); };
    io.inspectClip = [](const std::string& path, ClipFileSummary& out) {
        const Asset::AnimationClipSummary summary = Asset::InspectAnimationClipFileSummary(PathFromUtf8(path));
        out.valid = summary.valid;
        out.conformed = summary.conformed;
        out.hasRest = summary.hasRest;
        out.hasBones = summary.hasBones;
        out.durationSeconds = summary.durationSeconds;
        out.objectSampleCount = summary.objectSampleCount;
        out.eventCount = summary.eventCount;
        out.boneTrackCount = summary.boneTrackCount;
        out.objectTrackCount = summary.objectTrackCount;
        out.restBoneCount = summary.restBoneCount;
        out.morphTrackCount = summary.morphTrackCount;
        return true;
    };
    return io;
}

} // namespace AE::PoseDrive
