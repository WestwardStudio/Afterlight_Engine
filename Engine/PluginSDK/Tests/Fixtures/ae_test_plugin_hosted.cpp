// Copyright (c) 2026 Westward Studio. All Rights Reserved.

// Fixture for native_plugin_host_tests: an ABI 3 plugin built three ways by macro (default, AE_FIXTURE_DENIED: without
// the capability the service needs, AE_FIXTURE_FAILING: initialize fails). It reports to the test through a service
// that needs no capability ("ae.report.v1") and looks for one that does ("ae.test.v1"). Plain C ABI only, as a
// plugin built outside this repository would be.

#include "ae_plugin_abi.h"

#ifndef AE_FIXTURE_ID
#define AE_FIXTURE_ID "ae.test-hosted"
#endif

namespace {

struct ReportService {
    AeServiceHeader header;
    void (*note)(const char* what);
};

const ReportService* g_report = nullptr;

void Note(const char* what) {
    if (g_report != nullptr && g_report->note != nullptr) {
        g_report->note(what);
    }
}

void Cleanup1(void*) { Note("cleanup 1"); }
void Cleanup2(void*) { Note("cleanup 2"); }

#ifdef AE_FIXTURE_DENIED
const char* const kCapabilities[] = {"ae.test.other"};
#else
const char* const kCapabilities[] = {"ae.test.service"};
#endif

int32_t Initialize(const AeHost* host) {
    g_report = static_cast<const ReportService*>(host->getService(host, "ae.report.v1"));
    host->log(host, AE_LOG_INFO, "fixture", "initializing");
    const void* service = host->getService(host, "ae.test.v1");
#ifdef AE_FIXTURE_DENIED
    Note(service == nullptr ? "initialize: service missing" : "initialize: service found");
    return 0;
#else
    if (service == nullptr) {
        return 1;
    }
    host->onUnload(host, &Cleanup1, nullptr);
#ifdef AE_FIXTURE_FAILING
    Note("initialize: failing");
    return 1;
#else
    host->onUnload(host, &Cleanup2, nullptr);
    Note("initialize: service found");
    Note(host->abiVersion == AE_PLUGIN_ABI_VERSION ? "initialize: abi 3" : "initialize: wrong abi");
    return 0;
#endif
#endif
}

void Shutdown(const AeHost*) {
    Note("shutdown");
}

const AePluginDescriptor kDescriptor{
    AE_PLUGIN_ABI_VERSION,
    static_cast<uint32_t>(sizeof(AePluginDescriptor)),
    AE_FIXTURE_ID,
    "Hosted Fixture Plugin",
    1U,
    0U,
    0U,
    0U,
    AE_ENGINE_PROTOCOL_VERSION,
    kCapabilities,
    1U,
    &Initialize,
    &Shutdown,
};

} // namespace

extern "C" AE_PLUGIN_EXPORT const AePluginDescriptor* AeNativePluginEntry() {
    return &kDescriptor;
}
