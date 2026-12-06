// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_library_clips.h"

#include "ae_plugin.hpp"

#include <filesystem>
#include <optional>

namespace AE::PoseDrive {

std::vector<ClipName> ReadLibraryClipNames(const std::string& libraryPath, std::string* problem) {
    std::vector<ClipName> names;
    const auto fail = [&](const char* text) {
        if (problem != nullptr) {
            *problem = text;
        }
        return names;
    };
    if (libraryPath.empty()) {
        return fail("no animation library is named");
    }
    const std::filesystem::path relative(libraryPath);
    if (relative.is_absolute() || relative.has_root_name()) {
        return fail("the animation library must be a path inside the project");
    }
    for (const std::filesystem::path& part : relative) {
        if (part == "..") {
            return fail("the animation library must be a path inside the project");
        }
    }
    const std::filesystem::path absolute = std::filesystem::path(ae::ContentRoot()) / relative;
    const std::optional<std::string> payload = ae::ReadAssetFile(absolute.string(), AE_ASSET_KIND_ANIMATION_LIBRARY);
    if (!payload) {
        return fail("the animation library cannot be read");
    }
    if (!ParseClipNames(*payload, names)) {
        names.clear();
        return fail("the file is not a valid animation library");
    }
    return names;
}

} // namespace AE::PoseDrive
