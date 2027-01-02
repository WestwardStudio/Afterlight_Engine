// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "project_file_index.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>

#include "project_tree_helpers.h"

#include "i_asset_database.h"
#include "asset_type_registry.h"

namespace AE::Asset {
namespace {

struct AssetHeaderStamp final {
    std::filesystem::file_time_type modified;
    std::uintmax_t bytes;
    AssetKind kind;
};

using AssetHeaderCache = std::unordered_map<std::string, AssetHeaderStamp>;

[[nodiscard]] std::optional<AssetKind> CachedHeaderKind(const std::filesystem::path& absolutePath,
                                                       const std::filesystem::path& relativePath,
                                                       const std::string& key,
                                                       const AssetHeaderCache* prior, AssetHeaderCache& next,
                                                       bool& checked) {
    const std::string extension = NormalizeAssetPathExtension(relativePath);
    checked = IsCookableNativeEnvelopeExtension(extension);
    if (!checked) {
        return std::nullopt;
    }
    std::error_code timeError;
    std::error_code sizeError;
    const auto modified = std::filesystem::last_write_time(absolutePath, timeError);
    const auto bytes = std::filesystem::file_size(absolutePath, sizeError);
    if (!timeError && !sizeError && prior != nullptr) {
        const auto found = prior->find(key);
        if (found != prior->end() && found->second.modified == modified && found->second.bytes == bytes) {
            next.emplace(key, found->second);
            return found->second.kind;
        }
    }
    const auto header = ReadAeFileHeader(absolutePath);
    if (!header) return std::nullopt;
    if (!timeError && !sizeError) next.emplace(key, AssetHeaderStamp{modified, bytes, header->assetType});
    return header->assetType;
}

[[nodiscard]] bool ProjectFileEntryLess(const ProjectFileEntry& left, const ProjectFileEntry& right) {
    if (left.kind != right.kind) {
        return left.kind == ProjectFileEntryKind::Directory;
    }
#ifdef _WIN32
    return left.relativePath.generic_string() < right.relativePath.generic_string();
#else
    // The walker already supplies normalized paths with generic separators.
    return left.relativePath.native() < right.relativePath.native();
#endif
}

} // namespace

struct ProjectFileIndex::Impl {
    explicit Impl(std::filesystem::path configuredContentRoot)
        : contentRoot(Detail::NormalizeProjectContentRoot(std::move(configuredContentRoot))) {
        auto initial = std::make_shared<ProjectFileCatalogue>();
        initial->contentRoot = contentRoot;
        snapshot = std::move(initial);
    }

    std::filesystem::path contentRoot;
    mutable std::mutex mutex;
    std::atomic<std::uint64_t> request{};
    std::shared_ptr<const ProjectFileCatalogue> snapshot;
    std::shared_ptr<const AssetHeaderCache> assetHeaders;
};

ProjectFileIndex::ProjectFileIndex(std::filesystem::path contentRoot)
    : m_impl(std::make_shared<Impl>(std::move(contentRoot))) {}

ProjectFileIndex::~ProjectFileIndex() = default;

struct ProjectFileIndex::Pending final : ProjectFileRefresh {
    std::shared_ptr<Impl> owner;
    std::shared_ptr<const AssetRegistryReader> reader;
    std::shared_ptr<const ProjectFileCatalogue> base;
    std::shared_ptr<const AssetHeaderCache> priorHeaders;
    std::shared_ptr<ProjectFileCatalogue> next = std::make_shared<ProjectFileCatalogue>();
    std::shared_ptr<AssetHeaderCache> nextHeaders = std::make_shared<AssetHeaderCache>();
    std::uint64_t ticket;
    std::uint64_t revision;
    bool started = false;
    bool ready = false;

    Pending(std::shared_ptr<Impl> target, std::shared_ptr<const AssetRegistryReader> registry)
        : owner(std::move(target)), reader(std::move(registry)) {
        const std::lock_guard lock(owner->mutex);
        base = owner->snapshot;
        priorHeaders = owner->assetHeaders;
        ticket = ++owner->request;
        revision = reader ? reader->Revision() : 0U;
        next->contentRoot = owner->contentRoot;
        next->kindsIndexed = true;
    }

    bool Current() const override {
        return ticket == owner->request && reader && reader->Revision() == revision;
    }

    bool Build(const std::function<bool()>& cancelled) override {
        if (started) return false;
        started = true;
        const auto stop = [&] { return !Current() || (cancelled && cancelled()); };
        if (stop()) return false;
        ready = Scan([this] { return reader->ReadRecords(); }, stop) && !stop();
        return ready;
    }

    const ProjectFileSnapshot* CompleteSnapshot() const override {
        return ready ? next.get() : nullptr;
    }

    bool Publish(IProjectFileIndex& index, const IAssetDatabase& database) override {
        if (!ready || index.GetSharedSnapshot() != base || database.AcquireReader() != reader) return false;
        // An import may advance the revision between the cheap check and installation.
        // Hold a nonblocking registry revision lease through the short index publication.
        return reader->TryPublish(revision, [&] {
            const std::lock_guard lock(owner->mutex);
            if (owner->snapshot != base || !Current()) return false;
            ready = false;
            Install();
            return true;
        });
    }

    // Called under the publication lock. Keep the previous generation alive until
    // after unlocking. No filesystem work, callbacks or sorting under the lock.
    void Install() {
        next->refreshGeneration = owner->snapshot->refreshGeneration + 1U;
        owner->snapshot = next;
        owner->assetHeaders = nextHeaders;
        ++owner->request;
    }

    bool Scan(const std::function<std::vector<AssetRecord>()>& read, const std::function<bool()>& stop) {
        auto& refreshedSnapshot = *next;
        const auto& configuredContentRoot = next->contentRoot;
        // An empty configured root never means the process working directory. It is
        // a deliberate disabled/empty browser state, identical to a missing root.
        if (configuredContentRoot.empty()) {
            return true;
        }

        std::error_code errorCode;
        const std::filesystem::path absoluteContentRoot =
            std::filesystem::absolute(configuredContentRoot, errorCode).lexically_normal();
        if (errorCode) {
            return false;
        }

        const std::filesystem::file_status rootStatus = std::filesystem::symlink_status(absoluteContentRoot, errorCode);
        if (errorCode && errorCode != std::errc::no_such_file_or_directory) {
            return false;
        }
        if (errorCode == std::errc::no_such_file_or_directory || !std::filesystem::exists(rootStatus)) {
            errorCode.clear();
            return true;
        }
        if (std::filesystem::is_symlink(rootStatus) || !std::filesystem::is_directory(rootStatus)) {
            return false;
        }
        refreshedSnapshot.contentRootExists = true;

        std::map<std::string, AssetGuid> registeredAssetsByRelativePath;
        {
            const auto records = read();
            if (stop()) return false;
            registeredAssetsByRelativePath = Detail::BuildRegisteredAssetsByRelativePath(absoluteContentRoot, records);
        }

        // The traversal itself - iterator lifecycle, symlink fencing, root-boundary checks - is
        // shared with ProjectChangeWatcher (Detail::WalkProjectContentTree); the index keeps
        // its historical silent-failure contract and discards the diagnostic.
        nextHeaders->reserve(registeredAssetsByRelativePath.size());
        refreshedSnapshot.entries.reserve(registeredAssetsByRelativePath.size());
        std::string walkDiagnostic;
        const auto indexOneEntry = [&refreshedSnapshot, &registeredAssetsByRelativePath, this, &stop](
                                       const std::filesystem::path& absoluteEntryPath,
                                       const std::filesystem::path& relativePath,
                                       const ProjectFileEntryKind kind) {
            if (stop()) return false;
            ProjectFileEntry indexedEntry;
            indexedEntry.relativePath = relativePath;
            indexedEntry.kind = kind;
            if (kind == ProjectFileEntryKind::File) {
                const auto key = relativePath.generic_string();
                const auto registeredIt = registeredAssetsByRelativePath.find(key);
                if (registeredIt != registeredAssetsByRelativePath.end()) {
                    indexedEntry.registeredAssetGuid = registeredIt->second;
                }
                const auto headerKind = CachedHeaderKind(absoluteEntryPath, relativePath, key,
                                                         priorHeaders.get(), *nextHeaders,
                                                         indexedEntry.headerChecked);
                if (headerKind) indexedEntry.headerKind = *headerKind;
                indexedEntry.entityPrefab = headerKind == AssetKind::Prefab;
                indexedEntry.sceneLevel = headerKind == AssetKind::Scene &&
                                          NormalizeAssetPathExtension(relativePath) == "asset";
            }
            refreshedSnapshot.entries.push_back(std::move(indexedEntry));
            return true;
        };
        if (!Detail::WalkProjectContentTree(absoluteContentRoot, walkDiagnostic, indexOneEntry)) {
            return false;
        }

        if (stop()) return false;
        std::sort(refreshedSnapshot.entries.begin(), refreshedSnapshot.entries.end(), ProjectFileEntryLess);
        for (std::size_t i = 0; i < refreshedSnapshot.entries.size(); ++i) {
            const auto& entry = refreshedSnapshot.entries[i];
            const auto kind = static_cast<std::uint32_t>(entry.headerKind);
            if (entry.registeredAssetGuid && kind != 0U) refreshedSnapshot.registeredByKind[kind].push_back(i);
        }
        return true;
    }
};

std::shared_ptr<ProjectFileRefresh> ProjectFileIndex::PrepareRefresh(const IAssetDatabase& database) {
    auto reader = database.AcquireReader();
    if (!reader) return {};
    return std::make_shared<Pending>(m_impl, std::move(reader));
}

bool ProjectFileIndex::Refresh(const IAssetDatabase& assetDatabase) {
    Pending pending(m_impl, {});
    if (!pending.Scan([&] { return assetDatabase.GetRegisteredAssets(); }, [] { return false; })) return false;
    const std::lock_guard lock(m_impl->mutex);
    pending.Install();
    return true;
}

ProjectFileSnapshot ProjectFileIndex::GetSnapshot() const {
    return *GetSharedSnapshot();
}

std::shared_ptr<const ProjectFileCatalogue> ProjectFileIndex::GetSharedSnapshot() const {
    const std::lock_guard<std::mutex> lock(m_impl->mutex);
    return m_impl->snapshot;
}

std::filesystem::path ProjectFileIndex::GetContentRoot() const {
    return m_impl->contentRoot;
}

std::uint64_t ProjectFileIndex::GetRefreshGeneration() const {
    const std::lock_guard<std::mutex> lock(m_impl->mutex);
    return m_impl->snapshot->refreshGeneration;
}

} // namespace AE::Asset
