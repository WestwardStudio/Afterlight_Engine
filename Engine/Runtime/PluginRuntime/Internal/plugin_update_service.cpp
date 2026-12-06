// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "plugin_runtime_internal.h"

#include "plugin_host_context.h"
#include "plugin_services_runtime.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <string>
#include <vector>

namespace AE::PluginRuntime {

namespace {

constexpr std::size_t kMaximumPerPlugin = 32U;

struct Entry final {
    std::uint64_t handle = 0U;
    std::string plugin;
    AeUpdateFn callback = nullptr;
    void* user = nullptr;
};

std::mutex g_mutex;
std::vector<Entry> g_entries;
std::uint64_t g_nextHandle = 1U;

void RemovePlugin(const std::string& plugin) {
    std::scoped_lock lock(g_mutex);
    std::erase_if(g_entries, [&plugin](const Entry& entry) { return entry.plugin == plugin; });
}

AeResult Register(const AeHost* host, const AeUpdateFn callback, void* user, std::uint64_t* handle) {
    Plugins::PluginHostContext* const context = Plugins::PluginHostContext::From(host);
    if (context == nullptr || !context->HasCapability(AE_CAPABILITY_RUNTIME_UPDATE)) {
        return AE_ERR_DENIED;
    }
    if (context->IsShuttingDown()) {
        return AE_ERR_SHUTTING_DOWN;
    }
    if (callback == nullptr || handle == nullptr || host->pluginId == nullptr) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    const std::string plugin = host->pluginId;
    bool first = false;
    {
        std::scoped_lock lock(g_mutex);
        const auto mine = static_cast<std::size_t>(std::ranges::count_if(g_entries, [&plugin](const Entry& e) { return e.plugin == plugin; }));
        if (mine >= kMaximumPerPlugin) {
            return AE_ERR_BUSY;
        }
        first = mine == 0U;
        g_entries.push_back(Entry{g_nextHandle, plugin, callback, user});
        *handle = g_nextHandle++;
    }
    if (first) {
        // Before the library goes, whatever it left registered goes too. (A plugin that unregisters everything and
        // registers again adds a second remover, which finds nothing: harmless.)
        context->OnUnload([plugin] { RemovePlugin(plugin); });
    }
    return AE_OK;
}

AeResult Unregister(const AeHost* host, const std::uint64_t handle) {
    if (host == nullptr || host->pluginId == nullptr) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    const std::string plugin = host->pluginId;
    std::scoped_lock lock(g_mutex);
    const auto found = std::ranges::find_if(g_entries, [&](const Entry& e) { return e.handle == handle && e.plugin == plugin; });
    if (found == g_entries.end()) {
        return AE_ERR_NOT_FOUND;
    }
    g_entries.erase(found);
    return AE_OK;
}

const AeUpdateService kTable{
    {static_cast<std::uint32_t>(sizeof(AeUpdateService)), 1U},
    &Register,
    &Unregister,
};

} // namespace

const AeUpdateService* UpdateServiceTable() noexcept {
    return &kTable;
}

void RunPluginUpdates(const float deltaSeconds) {
    if (!std::isfinite(deltaSeconds) || deltaSeconds < 0.0F) {
        return;
    }
    std::vector<Entry> snapshot;
    {
        std::scoped_lock lock(g_mutex);
        snapshot = g_entries;
    }
    for (const Entry& entry : snapshot) {
        {
            // One that an earlier callback of this frame removed does not run.
            std::scoped_lock lock(g_mutex);
            if (std::ranges::none_of(g_entries, [&entry](const Entry& e) { return e.handle == entry.handle; })) {
                continue;
            }
        }
        entry.callback(entry.user, deltaSeconds);
    }
}

} // namespace AE::PluginRuntime
