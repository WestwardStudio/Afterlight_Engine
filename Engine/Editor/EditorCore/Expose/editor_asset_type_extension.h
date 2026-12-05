// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace AE::Editor {

/// What a plugin supplies for an asset type the editor lists but does not itself edit: how to make a fresh asset and
/// how to open one in the plugin's editor. The Asset Table's "Add" menu, its "Open" actions and a double click go
/// through these, so EditorCore never links the plugin.
struct EditorAssetTypeExtension final {
    /// The file extension with its dot, lower case (".aeposedb").
    std::string extension;
    /// The name the Add menu and the type column show ("Pose Database").
    std::string label;
    /// The Add menu submenu the entry goes under ("Animation").
    std::string addGroup;
    /// Writes a new, valid asset at `absolutePath`; false when it could not.
    std::function<bool(const std::filesystem::path& absolutePath)> create;
    /// Opens `absolutePath` in the plugin's editor; false when it could not.
    std::function<bool(const std::filesystem::path& absolutePath)> open;
};

/// The asset types plugins have registered. Thread-safe.
class EditorAssetTypeRegistry final {
public:
    /// False when the extension is empty, not dotted lower case, or already registered.
    [[nodiscard]] bool Register(EditorAssetTypeExtension extension);
    /// Removes the extension's entry; false when there is none.
    bool Unregister(const std::string& extension);
    /// A copy of the entry, or an entry with an empty extension when none is registered.
    [[nodiscard]] EditorAssetTypeExtension Find(const std::string& extension) const;
    /// All entries, in registration order.
    [[nodiscard]] std::vector<EditorAssetTypeExtension> List() const;
    [[nodiscard]] std::size_t Count() const;

private:
    mutable std::mutex m_mutex;
    std::vector<EditorAssetTypeExtension> m_entries;
};

/// The registry the editor consults.
[[nodiscard]] EditorAssetTypeRegistry& EditorAssetTypes();

} // namespace AE::Editor
