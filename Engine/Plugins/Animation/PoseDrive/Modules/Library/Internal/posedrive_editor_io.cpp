// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_editor_io.h"

#include "ae_plugin.hpp"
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
        const std::shared_ptr<const PoseClip> clip = LoadPoseClip(path);
        if (!clip) {
            return false;
        }
        out.valid = true;
        out.conformed = clip->Conformed();
        out.hasRest = !clip->Bones().empty();
        out.hasBones = clip->Skeletal() && !clip->Bones().empty();
        out.durationSeconds = clip->Duration();
        out.eventCount = clip->Markers().size();
        out.restBoneCount = clip->Bones().size();
        // The public animation service exposes the skeleton and markers, not per-track or object/morph counts.
        return true;
    };
    return io;
}

} // namespace AE::PoseDrive
