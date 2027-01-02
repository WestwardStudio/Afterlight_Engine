// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_document.h"

namespace AE::PoseDrive {

/// Where the editor's documents find their files: the engine's asset service (read and write of `.ae*` files, a
/// guid's file) and its animation service (a clip file as PoseDrive's runtime sees a clip).
[[nodiscard]] DocumentIo MakeEditorIo(bool deferClipInspection = false);

} // namespace AE::PoseDrive
