// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace AE::Plugins {

/// A service the engine offers to plugins: a table of C function pointers (it begins with an `AeServiceHeader`), the
/// capability a plugin must declare to find it, and the id it is found by ("ae.assets.v1").
struct PluginServiceEntry final {
    std::string id;
    const void* table = nullptr;
    /// Empty: any plugin may find it.
    std::string requiredCapability;
};

/// The engine's services, by id. Engine subsystems register theirs at startup; the plugin host answers
/// `AeHost::getService` from it. Thread-safe.
class PluginServiceRegistry final {
public:
    /// False when the id is empty or not "name.vN", the table is null or its header is too small for one, or the id is
    /// taken. The table must stay valid until it is unregistered.
    [[nodiscard]] bool Register(std::string id, const void* table, std::string requiredCapability = {});
    bool Unregister(std::string_view id);
    /// A copy of the entry, or an entry with a null table when there is none.
    [[nodiscard]] PluginServiceEntry Find(std::string_view id) const;
    [[nodiscard]] std::vector<PluginServiceEntry> List() const;
    [[nodiscard]] std::size_t Count() const;

private:
    mutable std::mutex m_mutex;
    std::vector<PluginServiceEntry> m_entries;
};

/// The registry the engine's plugin manager answers `getService` from. The editor and the runtime register their
/// services into it at startup, before plugins load.
[[nodiscard]] PluginServiceRegistry& GlobalPluginServices();

} // namespace AE::Plugins
