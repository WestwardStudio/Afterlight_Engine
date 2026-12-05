// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "plugin_host_context.h"

#include "plugin_service_registry.h"

#include <chrono>
#include <new>

namespace AE::Plugins {

namespace {

PluginHostContext* Of(const AeHost* host) noexcept {
    return PluginHostContext::From(host);
}

void* HostAllocate(const AeHost*, const std::size_t size, const std::size_t alignment) {
    const std::size_t safe = alignment < sizeof(void*) ? sizeof(void*) : alignment;
    return ::operator new(size, std::align_val_t(safe), std::nothrow);
}

void HostDeallocate(const AeHost*, void* pointer, const std::size_t alignment) {
    if (pointer == nullptr) {
        return;
    }
    const std::size_t safe = alignment < sizeof(void*) ? sizeof(void*) : alignment;
    ::operator delete(pointer, std::align_val_t(safe));
}

std::uint64_t HostMonotonicNs(const AeHost*) {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count()) + 1U;
}

} // namespace

PluginHostContext::PluginHostContext(std::string pluginId, std::vector<std::string> capabilities,
                                     PluginServiceRegistry* services, PluginLogSink* sink)
    : m_pluginId(std::move(pluginId)), m_capabilities(capabilities.begin(), capabilities.end()), m_services(services),
      m_sink(sink) {
    m_host.structSize = static_cast<std::uint32_t>(sizeof(AeHost));
    m_host.abiVersion = AE_PLUGIN_ABI_VERSION;
    m_host.context = this;
    m_host.pluginId = m_pluginId.c_str();
    m_host.log = [](const AeHost* host, const int32_t level, const char* category, const char* message) {
        PluginHostContext* const self = Of(host);
        if (self == nullptr || message == nullptr || self->m_sink == nullptr || !*self->m_sink) {
            return;
        }
        (*self->m_sink)(static_cast<int>(level), self->m_pluginId, category != nullptr ? category : "", message);
    };
    m_host.allocate = &HostAllocate;
    m_host.deallocate = &HostDeallocate;
    m_host.monotonicTimeNs = &HostMonotonicNs;
    m_host.getService = [](const AeHost* host, const char* serviceId) -> const void* {
        PluginHostContext* const self = Of(host);
        if (self == nullptr || serviceId == nullptr || self->m_services == nullptr) {
            return nullptr;
        }
        const PluginServiceEntry entry = self->m_services->Find(serviceId);
        if (entry.table == nullptr) {
            return nullptr;
        }
        if (!entry.requiredCapability.empty() && !self->HasCapability(entry.requiredCapability)) {
            if (self->m_sink != nullptr && *self->m_sink) {
                (*self->m_sink)(AE_LOG_WARNING, self->m_pluginId, "plugin-host",
                                "The service '" + entry.id + "' needs the capability '" + entry.requiredCapability +
                                    "', which the plugin did not declare.");
            }
            return nullptr;
        }
        return entry.table;
    };
    m_host.onUnload = [](const AeHost* host, void (*callback)(void*), void* user) -> AeResult {
        PluginHostContext* const self = Of(host);
        if (self == nullptr || callback == nullptr) {
            return AE_ERR_INVALID_ARGUMENT;
        }
        return self->OnUnload([callback, user] { callback(user); }) ? AE_OK : AE_ERR_SHUTTING_DOWN;
    };
}

PluginHostContext* PluginHostContext::From(const AeHost* host) noexcept {
    if (host == nullptr || host->structSize < sizeof(AeHost) || host->context == nullptr) {
        return nullptr;
    }
    auto* const context = static_cast<PluginHostContext*>(host->context);
    return context->Host() == host ? context : nullptr;
}

bool PluginHostContext::HasCapability(const std::string_view capability) const {
    return m_capabilities.contains(std::string(capability));
}

bool PluginHostContext::OnUnload(std::function<void()> cleanup) {
    if (m_closed || !cleanup) {
        return false;
    }
    m_cleanups.push_back(std::move(cleanup));
    return true;
}

void PluginHostContext::RunUnload() noexcept {
    m_closed = true;
    while (!m_cleanups.empty()) {
        std::function<void()> cleanup = std::move(m_cleanups.back());
        m_cleanups.pop_back();
        try {
            cleanup();
        } catch (...) {
            // A throwing cleanup cannot stop the rest: the plugin is going either way.
        }
    }
}

} // namespace AE::Plugins
