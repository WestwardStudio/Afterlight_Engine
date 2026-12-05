// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "ae_plugin.hpp"
#include "posedrive_clip.h"

#include <memory>
#include <string>

namespace AE::PoseDrive {

/// A clip file read through the engine's animation service (`ae.animation.v1`), as PoseDrive's runtime sees a clip.
/// Null when the file cannot be read.
[[nodiscard]] std::shared_ptr<const PoseClip> LoadPoseClip(const std::string& path);

} // namespace AE::PoseDrive
