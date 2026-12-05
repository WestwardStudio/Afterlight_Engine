// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_clip.h"

#include <memory>

namespace AE::Asset {
struct AnimationClipAsset;
} // namespace AE::Asset

namespace AE::PoseDrive {

/// An engine animation clip as PoseDrive's runtime sees a clip. The editor's own side of the plugin boundary: the
/// runtime never meets the engine's asset types.
[[nodiscard]] std::shared_ptr<const PoseClip> MakeAssetClip(std::shared_ptr<const Asset::AnimationClipAsset> asset);

} // namespace AE::PoseDrive
