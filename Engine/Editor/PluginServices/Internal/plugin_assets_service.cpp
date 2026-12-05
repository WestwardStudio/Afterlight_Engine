// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "plugin_services_internal.h"

#include "ae_file_envelope.h"
#include "editor.h"
#include "editor_asset_type_extension.h"
#include "i_asset_database.h"
#include "i_project_file_index.h"
#include "plugin_host_context.h"
#include "plugin_services_editor.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>

namespace AE::PluginServices {

namespace {

/// Copies `text` to `buffer` (NUL-terminated, cut to `capacity`); the size it needs, NUL included.
std::uint32_t CopyOut(const std::string& text, char* buffer, const std::uint32_t capacity) {
    const std::uint32_t needed = static_cast<std::uint32_t>(text.size() + 1U);
    if (buffer != nullptr && capacity > 0U) {
        const std::uint32_t count = std::min<std::uint32_t>(capacity - 1U, static_cast<std::uint32_t>(text.size()));
        std::memcpy(buffer, text.data(), count);
        buffer[count] = '\0';
    }
    return needed;
}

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
    if (context == nullptr || type == nullptr || type->structSize < sizeof(AeAssetTypeDesc) || type->extension == nullptr ||
        type->label == nullptr || type->create == nullptr || type->open == nullptr) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    if (context->IsShuttingDown()) {
        return AE_ERR_SHUTTING_DOWN;
    }
    Editor::EditorAssetTypeExtension entry;
    entry.extension = type->extension;
    entry.label = type->label;
    entry.addGroup = type->addGroup != nullptr ? type->addGroup : "";
    const auto create = type->create;
    const auto open = type->open;
    void* const user = type->user;
    entry.create = [create, user](const std::filesystem::path& path) { return create(user, Utf8(path).c_str()) == AE_OK; };
    entry.open = [open, user](const std::filesystem::path& path) { return open(user, Utf8(path).c_str()) == AE_OK; };
    const std::string extension = entry.extension;
    if (!Editor::EditorAssetTypes().Register(std::move(entry))) {
        return Editor::EditorAssetTypes().Find(extension).extension.empty() ? AE_ERR_INVALID_ARGUMENT : AE_ERR_BUSY;
    }
    // The type belongs to the plugin: it goes with it, before the library (and the callbacks in it) is unmapped.
    {
        std::lock_guard lock(g_ownedMutex);
        Owned()[context].insert(extension);
    }
    context->OnUnload([context, extension] {
        Editor::EditorAssetTypes().Unregister(extension);
        std::lock_guard lock(g_ownedMutex);
        Owned().erase(context);
    });
    return AE_OK;
}

std::uint32_t CopyContentRoot(const AeHost*, char* buffer, const std::uint32_t capacity) {
    Editor::Editor* const editor = BoundEditor();
    if (editor == nullptr) {
        return 0U;
    }
    const std::filesystem::path root = editor->GetActiveServices().GetProjectFileIndex().GetSnapshot().contentRoot;
    return root.empty() ? 0U : CopyOut(Utf8(root), buffer, capacity);
}

std::uint32_t ListFiles(const AeHost*, const char* extension, AeProjectFileFn callback, void* user) {
    Editor::Editor* const editor = BoundEditor();
    if (editor == nullptr || callback == nullptr) {
        return 0U;
    }
    const Asset::ProjectFileSnapshot snapshot = editor->GetActiveServices().GetProjectFileIndex().GetSnapshot();
    std::uint32_t count = 0U;
    for (const Asset::ProjectFileEntry& entry : snapshot.entries) {
        if (entry.kind != Asset::ProjectFileEntryKind::File) {
            continue;
        }
        if (extension != nullptr && entry.relativePath.extension() != extension) {
            continue;
        }
        callback(user, Utf8(entry.relativePath).c_str(), entry.registeredAssetGuid.has_value() ? entry.registeredAssetGuid->value : 0U);
        ++count;
    }
    return count;
}

std::uint32_t ResolveGuid(const AeHost*, const std::uint64_t guid, char* buffer, const std::uint32_t capacity) {
    Editor::Editor* const editor = BoundEditor();
    if (editor == nullptr || guid == 0U) {
        return 0U;
    }
    const std::filesystem::path path = editor->GetActiveServices().GetAssetDatabase().Resolve(Asset::AssetGuid{guid});
    return path.empty() ? 0U : CopyOut(Utf8(path), buffer, capacity);
}

std::uint32_t ReadAssetFile(const AeHost*, const char* absolutePath, const std::uint32_t kind, std::uint8_t* data,
                            const std::uint32_t capacity) {
    if (absolutePath == nullptr) {
        return 0U;
    }
    const auto file = Asset::ReadAeFile(FromUtf8(absolutePath));
    if (!file.has_value() || static_cast<std::uint32_t>(file->first.assetType) != kind || file->second.empty() ||
        file->second.size() > 0xFFFFFFFFU) {
        return 0U;
    }
    if (data != nullptr) {
        std::memcpy(data, file->second.data(), std::min<std::size_t>(capacity, file->second.size()));
    }
    return static_cast<std::uint32_t>(file->second.size());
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
        if (owned == Owned().end() || !owned->second.contains(path.extension().string())) {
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

const AeAssetsService kTable{
    {static_cast<std::uint32_t>(sizeof(AeAssetsService)), 1U},
    &RegisterAssetType,
    &CopyContentRoot,
    &ListFiles,
    &ResolveGuid,
    &ReadAssetFile,
    &WriteAssetFile,
};

} // namespace

const AeAssetsService* AssetsServiceTable() noexcept {
    return &kTable;
}

} // namespace AE::PluginServices
