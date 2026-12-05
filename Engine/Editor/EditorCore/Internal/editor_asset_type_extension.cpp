// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "editor_asset_type_extension.h"

#include <algorithm>

namespace AE::Editor {

bool EditorAssetTypeRegistry::Register(EditorAssetTypeExtension extension) {
    const bool wellFormed = extension.extension.size() > 1U && extension.extension.front() == '.' &&
                            std::none_of(extension.extension.begin(), extension.extension.end(),
                                         [](const char c) { return c >= 'A' && c <= 'Z'; });
    if (!wellFormed || extension.label.empty() || !extension.create || !extension.open) {
        return false;
    }
    std::lock_guard lock(m_mutex);
    if (std::any_of(m_entries.begin(), m_entries.end(),
                    [&](const EditorAssetTypeExtension& e) { return e.extension == extension.extension; })) {
        return false;
    }
    m_entries.push_back(std::move(extension));
    return true;
}

bool EditorAssetTypeRegistry::Unregister(const std::string& extension) {
    std::lock_guard lock(m_mutex);
    return std::erase_if(m_entries, [&](const EditorAssetTypeExtension& e) { return e.extension == extension; }) > 0U;
}

EditorAssetTypeExtension EditorAssetTypeRegistry::Find(const std::string& extension) const {
    std::lock_guard lock(m_mutex);
    for (const EditorAssetTypeExtension& entry : m_entries) {
        if (entry.extension == extension) {
            return entry;
        }
    }
    return {};
}

std::vector<EditorAssetTypeExtension> EditorAssetTypeRegistry::List() const {
    std::lock_guard lock(m_mutex);
    return m_entries;
}

bool EditorAssetTypeRegistry::RegisterWindowHost(std::shared_ptr<IEditorAssetWindowHost> host) {
    if (host == nullptr) {
        return false;
    }
    std::lock_guard lock(m_mutex);
    if (std::find(m_hosts.begin(), m_hosts.end(), host) != m_hosts.end()) {
        return false;
    }
    m_hosts.push_back(std::move(host));
    return true;
}

bool EditorAssetTypeRegistry::UnregisterWindowHost(const IEditorAssetWindowHost* host) {
    std::lock_guard lock(m_mutex);
    return std::erase_if(m_hosts, [&](const std::shared_ptr<IEditorAssetWindowHost>& h) { return h.get() == host; }) > 0U;
}

std::vector<std::shared_ptr<IEditorAssetWindowHost>> EditorAssetTypeRegistry::WindowHosts() const {
    std::lock_guard lock(m_mutex);
    return m_hosts;
}

std::size_t EditorAssetTypeRegistry::Count() const {
    std::lock_guard lock(m_mutex);
    return m_entries.size();
}

EditorAssetTypeRegistry& EditorAssetTypes() {
    static EditorAssetTypeRegistry registry;
    return registry;
}

} // namespace AE::Editor
