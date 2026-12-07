// Copyright (c) 2026 Westward Studio. All Rights Reserved.

// Fixture for the editor's plugin services tests: an ABI 3 plugin that opens a window, listens for Entity Editors and
// adds a tab and a menu entry through "ae.windows.v1". Reports through "ae.report.v1". Plain C ABI only.

#include "ae_windows.h"

#include <cstdio>

namespace {

struct ReportService {
    AeServiceHeader header;
    void (*note)(const char* what);
};

const ReportService* g_report = nullptr;
const AeHost* g_host = nullptr;
const AeUiService* g_ui = nullptr;
const AeWindowsService* g_windows = nullptr;

void Note(const char* what) {
    if (g_report != nullptr && g_report->note != nullptr) {
        g_report->note(what);
    }
}

void NoteId(const char* what, const unsigned long long id) {
    char line[96];
    std::snprintf(line, sizeof(line), "%s=%llu", what, id);
    Note(line);
}

void OnFrame(void*) {
    Note("window frame");
}

void OnCloseRequested(void*) {
    Note("window close requested");
}

void OnMenu(void*) {
    Note("menu invoked");
}

void OnWorkspaceFrame(void*, const int32_t shown) {
    Note(shown != 0 ? "workspace frame shown" : "workspace frame hidden");
}

void OnWorkspaceSave(void*) {
    Note("workspace save");
}

void OnOpened(void*, const AeEntitySession session, const char* path) {
    char line[160];
    std::snprintf(line, sizeof(line), "entity opened %s", path);
    Note(line);
    const AeWidget slot = g_ui->create(g_host, AE_WIDGET_BUTTON);
    g_ui->setText(g_host, slot, AE_TEXT_VALUE, "Slot");
    g_windows->setEntitySlot(g_host, session, slot);
    const AeWidget body = g_ui->create(g_host, AE_WIDGET_LABEL);
    g_ui->setText(g_host, body, AE_TEXT_VALUE, "Tab body");
    AeWorkspaceDesc tab{};
    tab.structSize = sizeof(tab);
    tab.id = "tab-1";
    tab.name = "Fixture Tab";
    tab.icon = "file";
    tab.body = body;
    tab.onFrame = &OnWorkspaceFrame;
    tab.onSave = &OnWorkspaceSave;
    const AeWorkspace first = g_windows->addWorkspace(g_host, session, &tab);
    const AeWorkspace again = g_windows->addWorkspace(g_host, session, &tab);
    Note(first != 0U && first == again ? "same id, same tab" : "same id, new tab");
    NoteId("workspace", first);
    g_windows->setWorkspaceDirty(g_host, first, 1);
}

void OnClosed(void*, const AeEntitySession) {
    Note("entity closed");
}

const char* const kCapabilities[] = {"ae.editor.ui", "ae.editor.windows"};

int32_t Initialize(const AeHost* host) {
    g_host = host;
    g_report = static_cast<const ReportService*>(host->getService(host, "ae.report.v1"));
    g_ui = static_cast<const AeUiService*>(host->getService(host, AE_SERVICE_UI));
    g_windows = static_cast<const AeWindowsService*>(host->getService(host, AE_SERVICE_WINDOWS));
    if (g_ui == nullptr || g_windows == nullptr) {
        return 1;
    }
    const AeWidget body = g_ui->create(host, AE_WIDGET_VBOX);
    AeWindowDesc window{};
    window.structSize = sizeof(window);
    window.title = "Fixture Window";
    window.icon = "settings";
    window.width = 640;
    window.height = 480;
    window.body = body;
    window.onFrame = &OnFrame;
    window.onCloseRequested = &OnCloseRequested;
    const AeWindow opened = g_windows->createWindow(host, &window);
    NoteId("window", opened);
    window.body = 0U;
    Note(g_windows->createWindow(host, &window) == 0U ? "no body: refused" : "no body: accepted");

    AeEntitySessionDesc sessions{};
    sessions.structSize = sizeof(sessions);
    sessions.onOpened = &OnOpened;
    sessions.onClosed = &OnClosed;
    Note(g_windows->registerEntitySessions(host, &sessions) == AE_OK ? "sessions: ok" : "sessions: refused");
    Note(g_windows->registerEntitySessions(host, &sessions) == AE_ERR_BUSY ? "sessions again: busy" : "sessions again: accepted");

    Note(g_windows->addMenuItem(host, "Tools/Fixture/Run", "Ctrl+Alt+F", "play", &OnMenu, nullptr) == AE_OK ? "menu: ok"
                                                                                                          : "menu: refused");
    return 0;
}

void Shutdown(const AeHost*) {
    Note("shutdown");
}

const AePluginDescriptor kDescriptor{
    AE_PLUGIN_ABI_VERSION,
    static_cast<uint32_t>(sizeof(AePluginDescriptor)),
    "ae.test-windows",
    "Windows Fixture Plugin",
    1U,
    0U,
    0U,
    0U,
    AE_ENGINE_PROTOCOL_VERSION,
    kCapabilities,
    2U,
    &Initialize,
    &Shutdown,
};

} // namespace

extern "C" AE_PLUGIN_EXPORT const AePluginDescriptor* AeNativePluginEntry() {
    return &kDescriptor;
}
