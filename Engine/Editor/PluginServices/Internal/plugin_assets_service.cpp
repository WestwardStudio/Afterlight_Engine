// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "plugin_services_internal.h"

#include "ae_file_envelope.h"
#include "editor.h"
#include "engine_services.h"
#include "i_project_file_index.h"
#include "editor_asset_type_extension.h"
#include "plugin_host_context.h"
#include "plugin_services_editor.h"

#include <cstddef>
#include <span>
#include <map>
#include <mutex>
#include <set>
#include <string>

#include <cerrno>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__) || defined(__ANDROID__)
#include <fcntl.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace AE::PluginServices {

namespace {

std::string Utf8(const std::filesystem::path& path) {
    const std::u8string text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}

std::filesystem::path FromUtf8(const char* text) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(text)));
}

/// The extensions each plugin registered: the files it may write.
std::mutex g_ownedMutex;
std::map<const Plugins::PluginHostContext*, std::set<std::string>>& Owned() {
    static std::map<const Plugins::PluginHostContext*, std::set<std::string>> owned;
    return owned;
}

AeResult RegisterAssetType(const AeHost* host, const AeAssetTypeDesc* type) {
    Plugins::PluginHostContext* const context = Plugins::PluginHostContext::From(host);
    constexpr auto required = offsetof(AeAssetTypeDesc, assetKind) + sizeof(AeAssetTypeDesc::assetKind);
    if (context == nullptr || type == nullptr || type->structSize < required || type->extension == nullptr ||
        type->label == nullptr || type->create == nullptr || type->open == nullptr) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    if (context->IsShuttingDown()) {
        return AE_ERR_SHUTTING_DOWN;
    }
    Editor::EditorAssetTypeExtension entry;
    entry.extension = type->extension;
    entry.assetKind = type->assetKind;
    entry.label = type->label;
    entry.addGroup = type->addGroup != nullptr ? type->addGroup : "";
    constexpr auto flagsEnd = offsetof(AeAssetTypeDesc, flags) + sizeof(AeAssetTypeDesc::flags);
    entry.hideFromAdd = type->structSize >= flagsEnd && (type->flags & AE_ASSET_TYPE_HIDE_FROM_ADD) != 0U;
    const auto create = type->create;
    const auto open = type->open;
    void* const user = type->user;
    entry.create = [create, user](const std::filesystem::path& path) { return create(user, Utf8(path).c_str()) == AE_OK; };
    entry.open = [open, user](const std::filesystem::path& path) { return open(user, Utf8(path).c_str()) == AE_OK; };
    const std::string extension = entry.extension;
    const std::uint32_t assetKind = entry.assetKind;
    const std::string ownedKey = extension + "#" + std::to_string(assetKind);
    if (!Editor::EditorAssetTypes().Register(std::move(entry))) {
        return Editor::EditorAssetTypes().Find(extension, assetKind).extension.empty() ? AE_ERR_INVALID_ARGUMENT : AE_ERR_BUSY;
    }
    // The type belongs to the plugin: it goes with it, before the library (and the callbacks in it) is unmapped.
    {
        std::lock_guard lock(g_ownedMutex);
        Owned()[context].insert(ownedKey);
    }
    context->OnUnload([context, extension, assetKind, ownedKey] {
        Editor::EditorAssetTypes().Unregister(extension, assetKind);
        std::lock_guard lock(g_ownedMutex);
        if (auto owned = Owned().find(context); owned != Owned().end()) { owned->second.erase(ownedKey); if (owned->second.empty()) Owned().erase(owned); }
    });
    return AE_OK;
}

AeResult WriteAssetFile(const AeHost* host, const char* absolutePath, const std::uint32_t kind, const std::uint8_t* data,
                        const std::uint32_t size) {
    Plugins::PluginHostContext* const context = Plugins::PluginHostContext::From(host);
    if (context == nullptr || absolutePath == nullptr || (data == nullptr && size > 0U) || size == 0U) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    const std::filesystem::path path = FromUtf8(absolutePath);
    {
        std::lock_guard lock(g_ownedMutex);
        const auto owned = Owned().find(context);
        if (owned == Owned().end() || !owned->second.contains(path.extension().string() + "#" + std::to_string(kind))) {
            return AE_ERR_DENIED;
        }
    }
    if (!Asset::IsAeFilePayloadSizeValid(size)) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    const auto* const bytes = reinterpret_cast<const std::byte*>(data);
    return Asset::WriteAeFile(path, static_cast<Asset::AssetKind>(kind), std::vector<std::byte>(bytes, bytes + size)) ? AE_OK
                                                                                                                      : AE_ERR_FAILED;
}

AeResult RegisterProjectAsset(const AeHost* host, const char* absolutePath, const std::uint32_t kind) {
    Plugins::PluginHostContext* const context = Plugins::PluginHostContext::From(host);
    Editor::Editor* const editor = BoundEditor();
    if (context == nullptr || absolutePath == nullptr) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    if (editor == nullptr) {
        return AE_ERR_UNSUPPORTED;
    }
    if (context->IsShuttingDown()) {
        return AE_ERR_SHUTTING_DOWN;
    }
    const std::filesystem::path path = FromUtf8(absolutePath);
    if (!path.is_absolute()) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    {
        std::lock_guard lock(g_ownedMutex);
        const auto owned = Owned().find(context);
        if (owned == Owned().end() || !owned->second.contains(path.extension().string() + "#" + std::to_string(kind))) {
            return AE_ERR_DENIED;
        }
    }
    return editor->RegisterExistingProjectAsset(path, kind) ? AE_OK : AE_ERR_FAILED;
}

namespace fs = std::filesystem;
enum class Result { Created, AlreadyExists, InvalidPath, PublishedIndexFailed, Failed };

[[nodiscard]] bool IsInside(const fs::path& root, const fs::path& child) {
    const auto relative = child.lexically_relative(root);
    return !relative.empty() && !relative.is_absolute() && *relative.begin() != "..";
}

[[nodiscard]] Result PublishWithoutReplacing(const fs::path& staged, const fs::path& destination) {
#ifdef _WIN32
    // Same filesystem; no REPLACE_EXISTING or COPY_ALLOWED.
    if (::MoveFileExW(staged.c_str(), destination.c_str(), 0U)) {
        return Result::Created;
    }
    const auto error = ::GetLastError();
    return error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS ? Result::AlreadyExists : Result::Failed;
#elif defined(SYS_renameat2)
    constexpr unsigned int kRenameNoReplace = 1U;  // Linux RENAME_NOREPLACE UAPI, also used by Android.
    if (::syscall(SYS_renameat2, AT_FDCWD, staged.c_str(), AT_FDCWD, destination.c_str(), kRenameNoReplace) == 0) {
        return Result::Created;
    }
    const int error = errno;
    if (error == EEXIST) {
        return Result::AlreadyExists;
    }
    if (error != ENOSYS && error != EINVAL && error != EOPNOTSUPP && error != EPERM) {
        return Result::Failed;
    }
#endif
#ifndef _WIN32
    // On older POSIX filesystems/kernels, hard-link publication has the same no-clobber semantics.
    // Never fall back to plain rename or an existence check followed by a write.
    std::error_code linkError;
    fs::create_hard_link(staged, destination, linkError);
    return !linkError ? Result::Created
                      : (linkError == std::errc::file_exists ? Result::AlreadyExists : Result::Failed);
#endif
}

struct StagedFile final {
    fs::path directory;
    fs::path file;

    ~StagedFile() {
        std::error_code ignored;
        fs::remove(file, ignored);
        fs::remove(directory, ignored);
    }

    StagedFile(const StagedFile&) = delete;
    StagedFile& operator=(const StagedFile&) = delete;
    StagedFile(fs::path folder, fs::path temporary) : directory(std::move(folder)), file(std::move(temporary)) {}
};

Result CreateExclusive(Editor::Editor& editor, const fs::path& path, const std::uint32_t kind,
                       const std::span<const std::byte> payload) {
    if (!path.is_absolute() || path.filename().empty() ||
        path.filename() == "." || path.filename() == ".." || payload.empty() ||
        !Asset::IsAeFilePayloadSizeValid(payload.size())) {
        return Result::InvalidPath;
    }
    const auto content = editor.GetActiveServices().GetProjectFileIndex().GetContentRoot();
    if (!content.is_absolute()) {
        return Result::InvalidPath;
    }
    std::error_code error;
    const auto root = fs::canonical(content, error);
    if (error) {
        return Result::InvalidPath;
    }
    const auto parent = fs::canonical(path.parent_path(), error);
    if (error || !IsInside(root, parent) || !fs::is_directory(parent, error) || error) {
        return Result::InvalidPath;
    }
    const auto destination = parent / path.filename();
    const auto suffix = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    for (int attempt = 0; attempt < 32; ++attempt) {
        const auto directory = parent / (".ae-asset-create-" + suffix + "-" + std::to_string(attempt));
        if (!fs::create_directory(directory, error)) {
            if (!error || error == std::errc::file_exists) {
                continue;
            }
            return Result::Failed;
        }

        Result published = Result::Failed;
        {
            const StagedFile staged(directory, directory / "staged.aetmp");
            const auto bytes = Asset::EncodeAeFileEnvelope(static_cast<Asset::AssetKind>(kind),
                                                           std::vector<std::byte>(payload.begin(), payload.end()));
            std::ofstream out(staged.file, std::ios::binary);
            if (!out.is_open() || !out.write(reinterpret_cast<const char*>(bytes.data()),
                                               static_cast<std::streamsize>(bytes.size()))) {
                return Result::Failed;
            }
            out.close();
            if (!out) {
                return Result::Failed;
            }
            // Verify that the staged bytes describe the exact typed payload, including the final
            // size recorded when the stream closed. Invalid enum values fail the envelope reader.
            const auto header = Asset::ReadAeFileHeader(staged.file);
            if (!header || static_cast<std::uint32_t>(header->assetType) != kind ||
                fs::file_size(staged.file, error) != bytes.size() || error) {
                return Result::Failed;
            }
            published = PublishWithoutReplacing(staged.file, destination);
        }
        if (published != Result::Created) {
            return published;
        }
        // The filesystem and project index are not a single transaction. Do not blindly delete the
        // completed file if an index update fails; callers are told that it now exists.
        try {
            return editor.RegisterExistingProjectAsset(destination, kind) ? Result::Created : Result::PublishedIndexFailed;
        } catch (...) {
            return Result::PublishedIndexFailed;
        }
    }
    return Result::Failed;
}

AeResult CreateProjectAssetExclusive(const AeHost* host, const char* absolutePath, const std::uint32_t kind,
                                     const std::uint8_t* data, const std::uint32_t size) try {
    const auto* const context = Plugins::PluginHostContext::From(host);
    if (context == nullptr || !context->HasCapability(AE_CAPABILITY_EDITOR_ASSETS)) {
        return AE_ERR_DENIED;
    }
    if (absolutePath == nullptr || data == nullptr || size == 0U || !Asset::IsAeFilePayloadSizeValid(size)) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    if (std::this_thread::get_id() != BoundUiThread()) {
        return AE_ERR_WRONG_THREAD;
    }
    if (context->IsShuttingDown()) {
        return AE_ERR_SHUTTING_DOWN;
    }
    auto* const editor = BoundEditor();
    if (editor == nullptr) {
        return AE_ERR_UNSUPPORTED;
    }
    const auto path = FromUtf8(absolutePath);
    if (!path.is_absolute()) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    {
        std::lock_guard lock(g_ownedMutex);
        const auto owned = Owned().find(context);
        if (owned == Owned().end() || !owned->second.contains(path.extension().string() + "#" + std::to_string(kind))) {
            return AE_ERR_DENIED;
        }
    }
    switch (CreateExclusive(*editor, path, kind, {reinterpret_cast<const std::byte*>(data), size})) {
    case Result::Created: return AE_OK;
    case Result::AlreadyExists: return AE_ERR_BUSY;
    case Result::InvalidPath: return AE_ERR_INVALID_ARGUMENT;
    case Result::PublishedIndexFailed: return AE_ERR_ASSET_NOT_INDEXED;
    case Result::Failed: return AE_ERR_FAILED;
    }
    return AE_ERR_FAILED;
} catch (...) {
    // Exceptions must not escape across the native C ABI.
    return AE_ERR_FAILED;
}

const AeAssetsService kTable{
    {static_cast<std::uint32_t>(sizeof(AeAssetsService)), 3U},
    &RegisterAssetType,
    &WriteAssetFile,
    &RegisterProjectAsset,
    &CreateProjectAssetExclusive,
};

} // namespace

const AeAssetsService* AssetsServiceTable() noexcept {
    return &kTable;
}

} // namespace AE::PluginServices
