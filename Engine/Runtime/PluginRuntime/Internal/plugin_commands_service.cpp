// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "plugin_runtime_internal.h"

#include "plugin_host_context.h"
#include "plugin_services_runtime.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace AE::PluginRuntime {

namespace {

constexpr std::size_t kMaximumPerPlugin = 64U;
constexpr std::size_t kMinimumName = 3U;
constexpr std::size_t kMaximumName = 96U;
constexpr std::size_t kMaximumArgumentBytes = 1U << 20U;
constexpr std::size_t kMaximumAnswerBytes = 1U << 20U;

struct Command final {
    std::string plugin;
    AeCommandFn handler = nullptr;
    void* user = nullptr;
};

std::mutex g_mutex;
std::map<std::string, Command> g_commands;

[[nodiscard]] bool GoodName(const std::string& name) noexcept {
    return name.size() >= kMinimumName && name.size() <= kMaximumName &&
           std::ranges::all_of(name, [](const char c) {
               return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
           });
}

void RemovePlugin(const std::string& plugin) {
    std::scoped_lock lock(g_mutex);
    std::erase_if(g_commands, [&plugin](const auto& entry) { return entry.second.plugin == plugin; });
}

AeResult Register(const AeHost* host, const char* name, const AeCommandFn handler, void* user) {
    Plugins::PluginHostContext* const context = Plugins::PluginHostContext::From(host);
    if (context == nullptr || !context->HasCapability(AE_CAPABILITY_RUNTIME_COMMANDS)) {
        return AE_ERR_DENIED;
    }
    if (context->IsShuttingDown()) {
        return AE_ERR_SHUTTING_DOWN;
    }
    if (name == nullptr || handler == nullptr || host->pluginId == nullptr) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    const std::string text = name;
    const std::string plugin = host->pluginId;
    if (!GoodName(text) || text.rfind(plugin + ".", 0U) != 0U || text.size() == plugin.size() + 1U) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    bool first = false;
    {
        std::scoped_lock lock(g_mutex);
        if (g_commands.contains(text)) {
            return AE_ERR_BUSY;
        }
        const auto mine = static_cast<std::size_t>(std::ranges::count_if(g_commands, [&plugin](const auto& e) { return e.second.plugin == plugin; }));
        if (mine >= kMaximumPerPlugin) {
            return AE_ERR_BUSY;
        }
        first = mine == 0U;
        g_commands.emplace(text, Command{plugin, handler, user});
    }
    if (first) {
        context->OnUnload([plugin] { RemovePlugin(plugin); });
    }
    return AE_OK;
}

AeResult Unregister(const AeHost* host, const char* name) {
    if (host == nullptr || host->pluginId == nullptr || name == nullptr) {
        return AE_ERR_INVALID_ARGUMENT;
    }
    std::scoped_lock lock(g_mutex);
    const auto found = g_commands.find(name);
    if (found == g_commands.end() || found->second.plugin != host->pluginId) {
        return AE_ERR_NOT_FOUND;
    }
    g_commands.erase(found);
    return AE_OK;
}

const AeCommandsService kTable{
    {static_cast<std::uint32_t>(sizeof(AeCommandsService)), 1U},
    &Register,
    &Unregister,
};

} // namespace

const AeCommandsService* CommandsServiceTable() noexcept {
    return &kTable;
}

CommandResult InvokePluginCommand(const std::string& name, const std::string& argumentsJson) {
    CommandResult result;
    if (argumentsJson.size() > kMaximumArgumentBytes) {
        result.error = "the arguments are too large";
        return result;
    }
    Command command;
    {
        std::scoped_lock lock(g_mutex);
        const auto found = g_commands.find(name);
        if (found == g_commands.end()) {
            result.error = "no command \"" + name + "\"";
            return result;
        }
        command = found->second;
    }
    // The handler copies its answer out; a first call with a small buffer says how big it is.
    std::string buffer(512U, '\0');
    std::uint32_t needed = command.handler(command.user, argumentsJson.c_str(), buffer.data(), static_cast<std::uint32_t>(buffer.size()));
    if (needed == 0U) {
        result.error = "the command \"" + name + "\" failed";
        return result;
    }
    if (needed > buffer.size()) {
        if (needed > kMaximumAnswerBytes) {
            result.error = "the answer of \"" + name + "\" is too large";
            return result;
        }
        buffer.assign(needed, '\0');
        needed = command.handler(command.user, argumentsJson.c_str(), buffer.data(), static_cast<std::uint32_t>(buffer.size()));
        if (needed == 0U || needed > buffer.size()) {
            result.error = "the command \"" + name + "\" failed";
            return result;
        }
    }
    result.ok = true;
    result.answer.assign(buffer.c_str());
    return result;
}

std::vector<std::string> PluginCommandNames() {
    std::scoped_lock lock(g_mutex);
    std::vector<std::string> names;
    names.reserve(g_commands.size());
    for (const auto& entry : g_commands) {
        names.push_back(entry.first);
    }
    return names;
}

} // namespace AE::PluginRuntime
