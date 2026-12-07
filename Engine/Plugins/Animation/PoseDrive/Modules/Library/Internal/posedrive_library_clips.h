// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_clip_names.h"

#include <string>
#include <vector>

namespace AE::PoseDrive {

/// The clips of the animation library at `libraryPath` (from the project's content root), by the name each has in it.
/// Empty for a path that is empty, absolute or climbs out of the content root, or a file that is not an animation
/// library; `problem` says which when it is given.
[[nodiscard]] std::vector<ClipName> ReadLibraryClipNames(const std::string& libraryPath, std::string* problem = nullptr);

} // namespace AE::PoseDrive
