// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include "i_asset_importer.h"

namespace AE::Asset::Detail {
[[nodiscard]] std::filesystem::path ModelPublicationPath(const std::filesystem::path&, const IAssetDatabase&);

/// Convert into an isolated directory and register its dependencies as a group.
[[nodiscard]] bool ImportModelBatch(const std::filesystem::path& source, const std::filesystem::path& destination,
                                    IAssetDatabase& database, const AssetImportSettings& settings,
                                    const IAssetImporter::DatabaseAwareImportFunc& convert);
} // namespace AE::Asset::Detail
