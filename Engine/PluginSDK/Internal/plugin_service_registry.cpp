// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "plugin_service_registry.h"

#include "ae_plugin_abi.h"

#include <algorithm>
#include <cctype>

namespace AE::Plugins {

namespace {

/// "name.vN": lower case dotted words, ending in a version of digits.
[[nodiscard]] bool IsServiceId(const std::string_view id) {
    const std::size_t dot = id.rfind(".v");
    if (id.size() > 128U || dot == std::string_view::npos || dot == 0U || dot + 2U >= id.size()) {
        return false;
    }
    for (std::size_t i = dot + 2U; i < id.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(id[i]))) {
            return false;
        }
    }
    return std::all_of(id.begin(), id.begin() + static_cast<std::ptrdiff_t>(dot), [](const char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
    });
}

} // namespace

bool PluginServiceRegistry::Register(std::string id, const void* table, std::string requiredCapability) {
    if (!IsServiceId(id) || table == nullptr) {
        return false;
    }
    const auto* header = static_cast<const AeServiceHeader*>(table);
    if (header->structSize < sizeof(AeServiceHeader)) {
        return false;
    }
    std::lock_guard lock(m_mutex);
    if (std::any_of(m_entries.begin(), m_entries.end(), [&](const PluginServiceEntry& e) { return e.id == id; })) {
        return false;
    }
    m_entries.push_back(PluginServiceEntry{std::move(id), table, std::move(requiredCapability)});
    return true;
}

bool PluginServiceRegistry::Unregister(const std::string_view id) {
    std::lock_guard lock(m_mutex);
    return std::erase_if(m_entries, [&](const PluginServiceEntry& e) { return e.id == id; }) > 0U;
}

PluginServiceEntry PluginServiceRegistry::Find(const std::string_view id) const {
    std::lock_guard lock(m_mutex);
    for (const PluginServiceEntry& entry : m_entries) {
        if (entry.id == id) {
            return entry;
        }
    }
    return {};
}

std::vector<PluginServiceEntry> PluginServiceRegistry::List() const {
    std::lock_guard lock(m_mutex);
    return m_entries;
}

std::size_t PluginServiceRegistry::Count() const {
    std::lock_guard lock(m_mutex);
    return m_entries.size();
}

PluginServiceRegistry& GlobalPluginServices() {
    static PluginServiceRegistry registry;
    return registry;
}

} // namespace AE::Plugins
