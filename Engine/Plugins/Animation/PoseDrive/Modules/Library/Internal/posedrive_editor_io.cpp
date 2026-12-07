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
    return io;
}

} // namespace AE::PoseDrive
