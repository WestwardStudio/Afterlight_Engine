// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <filesystem>
#include <memory>

#include "i_project_file_index.h"

namespace AE::Asset {

/// Engine-standard cached, read-only project-content index. The configured
/// root is normalized once at construction; each successful Refresh() builds
/// a complete replacement snapshot before publishing it to readers.
class ProjectFileIndex final : public IProjectFileIndex {
public:
    explicit ProjectFileIndex(std::filesystem::path contentRoot);
    ~ProjectFileIndex() override;

    ProjectFileIndex(const ProjectFileIndex&) = delete;
    ProjectFileIndex& operator=(const ProjectFileIndex&) = delete;
    ProjectFileIndex(ProjectFileIndex&&) = delete;
    ProjectFileIndex& operator=(ProjectFileIndex&&) = delete;

    bool Refresh(const IAssetDatabase& assetDatabase) override;
    [[nodiscard]] ProjectFileSnapshot GetSnapshot() const override;
    [[nodiscard]] std::shared_ptr<const ProjectFileCatalogue> GetSharedSnapshot() const override;
    [[nodiscard]] std::filesystem::path GetContentRoot() const override;
    [[nodiscard]] std::uint64_t GetRefreshGeneration() const override;

    std::shared_ptr<ProjectFileRefresh> PrepareRefresh(const IAssetDatabase& database) override;

private:
    struct Impl;
    struct Pending;
    std::shared_ptr<Impl> m_impl;
};

} // namespace AE::Asset
