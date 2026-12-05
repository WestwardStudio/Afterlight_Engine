// Copyright (c) 2026 Westward Studio. All Rights Reserved.

// Fixture for the editor's plugin services tests: an ABI 3 plugin that registers an asset type through
// "ae.assets.v1" and reports what it was asked through "ae.report.v1". Plain C ABI only.

#include "ae_assets.h"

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

AeResult Create(void*, const char* path) {
    Note("create");
    Note(path);
    return AE_OK;
}

AeResult Open(void*, const char* path) {
    Note("open");
    Note(path);
    return AE_OK;
}

const char* const kCapabilities[] = {"ae.editor.assets"};

int32_t Initialize(const AeHost* host) {
    g_report = static_cast<const ReportService*>(host->getService(host, "ae.report.v1"));
    const auto* assets = static_cast<const AeAssetsService*>(host->getService(host, AE_SERVICE_ASSETS));
    if (assets == nullptr) {
        return 1;
    }
    AeAssetTypeDesc type{};
    type.structSize = sizeof(type);
    type.extension = ".aetest";
    type.label = "Test Asset";
    type.addGroup = "Tests";
    type.create = &Create;
    type.open = &Open;
    if (assets->registerAssetType(host, &type) != AE_OK) {
        return 2;
    }
    // The same extension again is refused as taken.
    Note(assets->registerAssetType(host, &type) == AE_ERR_BUSY ? "second register: busy" : "second register: accepted");
    type.extension = "no-dot";
    Note(assets->registerAssetType(host, &type) == AE_OK ? "bad extension: accepted" : "bad extension: refused");
    return 0;
}

void Shutdown(const AeHost*) {
    Note("shutdown");
}

const AePluginDescriptor kDescriptor{
    AE_PLUGIN_ABI_VERSION,
    static_cast<uint32_t>(sizeof(AePluginDescriptor)),
    "ae.test-assets",
    "Assets Fixture Plugin",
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
