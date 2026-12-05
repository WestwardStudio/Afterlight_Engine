// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "ae_assets.h"
#include "ae_ui.h"

#include <thread>

namespace AE::PluginServices {

/// The service tables; each lives for the whole run.
[[nodiscard]] const AeAssetsService* AssetsServiceTable() noexcept;

[[nodiscard]] const AeUiService* UiServiceTable() noexcept;

/// The thread that bound the editor (the UI thread); a default id while none is bound.
[[nodiscard]] std::thread::id BoundUiThread() noexcept;

} // namespace AE::PluginServices
