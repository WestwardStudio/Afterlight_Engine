// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "ae_plugin_abi.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace AE::Plugins {

class PluginServiceRegistry;

/// Where the plugin host sends what plugins log: (level, plugin id, category, message). Called from any thread.
using PluginLogSink = std::function<void(int level, std::string_view plugin, std::string_view category, std::string_view message)>;

/// What the host knows about one loaded plugin, and the `AeHost` table made for it. An engine service implements its
/// C functions against this: `PluginHostContext::From(host)` says which plugin is calling, whether it declared a
/// capability, and takes cleanups that run when that plugin unloads (its windows closed, its asset types removed, its
/// widgets destroyed) before its library is unmapped.
class PluginHostContext final {
public:
    PluginHostContext(std::string pluginId, std::vector<std::string> capabilities, PluginServiceRegistry* services,
                      PluginLogSink* sink);
    PluginHostContext(const PluginHostContext&) = delete;
    PluginHostContext& operator=(const PluginHostContext&) = delete;

    /// The context behind a host table (null for a null table or one this host did not make).
    [[nodiscard]] static PluginHostContext* From(const AeHost* host) noexcept;

    [[nodiscard]] const AeHost* Host() const noexcept {
        return &m_host;
    }
    [[nodiscard]] const std::string& PluginId() const noexcept {
        return m_pluginId;
    }
    [[nodiscard]] bool HasCapability(std::string_view capability) const;
    [[nodiscard]] bool IsShuttingDown() const noexcept {
        return m_closed;
    }
    /// Runs `cleanup` when the plugin unloads, last added first. False once the plugin is already unloading.
    bool OnUnload(std::function<void()> cleanup);
    /// Runs the cleanups and closes the context. Called by the host.
    void RunUnload() noexcept;

private:
    AeHost m_host{};
    std::string m_pluginId;
    std::unordered_set<std::string> m_capabilities;
    PluginServiceRegistry* m_services = nullptr;
    PluginLogSink* m_sink = nullptr;
    std::vector<std::function<void()>> m_cleanups;
    bool m_closed = false;
};

} // namespace AE::Plugins
