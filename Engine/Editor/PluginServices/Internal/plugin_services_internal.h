// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "ae_assets.h"

namespace AE::PluginServices {

/// The service tables; each lives for the whole run.
[[nodiscard]] const AeAssetsService* AssetsServiceTable() noexcept;

} // namespace AE::PluginServices
