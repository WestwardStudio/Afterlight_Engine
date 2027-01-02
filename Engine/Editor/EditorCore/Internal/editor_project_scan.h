// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "editor_loading_manager.h"
#include "i_project_file_index.h"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <unordered_map>

namespace AE::Editor::ProjectScanDetail {

inline void HashCombine64(std::uint64_t& seed, const std::uint64_t value) noexcept {
    seed ^= value + 0x9E3779B97F4A7C15ULL + (seed << 6U) + (seed >> 2U);
}

inline void HashString64(std::uint64_t& seed, const std::string_view text) noexcept {
    std::uint64_t h = 1469598103934665603ULL;
    for (const unsigned char ch : text) {
        h = (h ^ ch) * 1099511628211ULL;
    }
    HashCombine64(seed, h);
}

// A contribution is keyed by relative path. The tree signature can replace one
// known local write's stamp without walking or hashing the whole project again.
[[nodiscard]] inline std::uint64_t ObservedContentEntrySignature(const std::string_view key, const bool isDirectory,
                                                          const std::uintmax_t size, const std::int64_t mtimeTicks) noexcept {
    std::uint64_t signature = 1469598103934665603ULL;
    HashString64(signature, key);
    HashCombine64(signature, isDirectory ? 1ULL : 0ULL);
    HashCombine64(signature, static_cast<std::uint64_t>(size));
    HashCombine64(signature, static_cast<std::uint64_t>(mtimeTicks));
    // Avalanche each entry before XOR, so simultaneous size or mtime changes
    // on different paths do not cancel as simple additive deltas.
    signature = (signature ^ (signature >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    signature = (signature ^ (signature >> 27U)) * 0x94D049BB133111EBULL;
    return signature ^ (signature >> 31U);
}

inline bool IsModelSourcePath(const std::filesystem::path& path) {
    std::string extension = path.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](const unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return extension == ".glb" || extension == ".gltf" || extension == ".obj" || extension == ".fbx";
}

/// Own the full scan and watcher baseline until the editor can commit both.
/// Only the small subset of model sources goes through the import queue.
template<class ExternalFileStat>
struct Scan final {
    std::shared_ptr<Asset::ProjectFileRefresh> refresh;
    std::unordered_map<std::string, ExternalFileStat> files;
    Asset::ProjectFileSnapshot models;
    std::uint64_t signature{};
    bool complete = false;

    bool Collect(const Asset::ProjectFileSnapshot& snapshot, const std::function<bool()>& cancelled) {
        models.contentRoot = snapshot.contentRoot;
        files.reserve(snapshot.entries.size());
        signature = 1469598103934665603ULL;
        HashString64(signature, snapshot.contentRoot.generic_string());
        for (const Asset::ProjectFileEntry& entry : snapshot.entries) {
            if (cancelled()) return false;
            if (entry.kind == Asset::ProjectFileEntryKind::File && IsModelSourcePath(entry.relativePath)) {
                models.entries.push_back(entry);
            }
            const std::string key = entry.relativePath.generic_string();
            ExternalFileStat stat;
            stat.isDirectory = (entry.kind == Asset::ProjectFileEntryKind::Directory);
            if (!stat.isDirectory) {
                const std::filesystem::path absolute = snapshot.contentRoot / entry.relativePath;
                std::error_code ec;
                const auto wt = std::filesystem::last_write_time(absolute, ec);
                if (!ec) {
                    stat.mtimeTicks = static_cast<std::int64_t>(wt.time_since_epoch().count());
                    stat.size = std::filesystem::file_size(absolute, ec);
                }
            }
            signature ^= ObservedContentEntrySignature(key, stat.isDirectory, stat.size, stat.mtimeTicks);
            files.emplace(key, stat);
        }
        return !cancelled();
    }

    void Run(const EditorLoadCancellation& cancel, const EditorLoadProgressReporter& progress) {
        const auto stop = [&] { return cancel.IsCancellationRequested() || !refresh->Current(); };
        progress.Report(EditorLoadStage::Reading, 0.05F, "Scanning project files");
        if (!refresh->Build(stop)) return;
        progress.Report(EditorLoadStage::Processing, 0.75F, "Checking file changes");
        complete = Collect(*refresh->CompleteSnapshot(), stop);
    }
};

} // namespace AE::Editor::ProjectScanDetail
