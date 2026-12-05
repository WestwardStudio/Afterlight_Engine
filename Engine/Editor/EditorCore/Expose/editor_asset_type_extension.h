// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace AE::Editor {

class Editor;
class EditorHost;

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

/// A plugin's editor windows. The editor shell calls it once a frame: `Sync` before the frame begins (open, close and
/// refresh windows), `Render` after it begins (present them), and `Shutdown` when the editor closes.
class IEditorAssetWindowHost {
public:
    virtual ~IEditorAssetWindowHost() = default;
    virtual void Sync(Editor& editor, EditorHost& host) = 0;
    virtual void Render(Editor& editor, EditorHost& host) = 0;
    virtual void Shutdown(Editor& editor, EditorHost& host) = 0;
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

    /// Adds a window host; false for a null one or one that is already added.
    [[nodiscard]] bool RegisterWindowHost(std::shared_ptr<IEditorAssetWindowHost> host);
    bool UnregisterWindowHost(const IEditorAssetWindowHost* host);
    /// The hosts, in registration order (copied, so a host may unregister itself while it is called).
    [[nodiscard]] std::vector<std::shared_ptr<IEditorAssetWindowHost>> WindowHosts() const;

private:
    mutable std::mutex m_mutex;
    std::vector<EditorAssetTypeExtension> m_entries;
    std::vector<std::shared_ptr<IEditorAssetWindowHost>> m_hosts;
};

/// The registry the editor consults.
[[nodiscard]] EditorAssetTypeRegistry& EditorAssetTypes();

} // namespace AE::Editor
