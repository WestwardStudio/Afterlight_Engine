/* Copyright (c) 2026 Westward Studio. All Rights Reserved. */

#ifndef AE_WINDOWS_H
#define AE_WINDOWS_H

/*
 * ae.windows.v1 - windows, entity-editor tabs and menu entries.
 *
 * Capability: "ae.editor.windows". Editor only. UI thread only. Bodies are built with ae.ui.v1.
 *
 * A window a plugin opens is an editor window like the editor's own (title bar, menus, document tab, drag, resize,
 * the editor's theme). Windows open on the next frame; one that is open when the plugin unloads closes with it,
 * without calling the plugin again.
 *
 * Callbacks run on the UI thread inside the window they belong to.
 */

#include "ae_plugin_abi.h"
#include "ae_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AE_SERVICE_WINDOWS "ae.windows.v1"
#define AE_CAPABILITY_EDITOR_WINDOWS "ae.editor.windows"

typedef uint64_t AeWindow;          /* 0 is no window */
typedef uint64_t AeEntitySession;   /* one open Entity Editor */
typedef uint64_t AeWorkspace;       /* a tab the plugin added to an Entity Editor */

typedef struct AeWindowDesc {
    uint32_t structSize;
    const char* title;   /* the OS window's title */
    const char* tabName; /* the document tab in the header (NULL: the title) */
    const char* icon;    /* an icon name as in ae.ui.v1 (NULL: none) */
    int32_t width, height;
    AeWidget body;    /* what the window shows, under the header */
    AeWidget toolbar; /* an optional row between the header and the body (0: none) */
    /* Top-level menus of the header: each item is a menu (label, children). Replaced later with setWindowMenus. */
    const AeUiMenuItem* menus;
    uint32_t menuCount;
    void (*onFrame)(void* user);          /* once a frame while open */
    void (*onCloseRequested)(void* user); /* the close button or the header's X; the plugin decides (closeWindow) */
    void* user;
    /* Optional tail. When unfocused, dispatch this in place of onFrame. */
    void (*onBackgroundFrame)(void* user);
} AeWindowDesc;

typedef struct AeWorkspaceDesc {
    uint32_t structSize;
    const char* id; /* tells this tab from the others of the entity (the asset's path) */
    const char* name;
    const char* icon;
    AeWidget body;
    void (*onFrame)(void* user, int32_t shown); /* once a frame while the Entity Editor is open */
    void (*onSave)(void* user);
    void (*onCloseRequested)(void* user); /* the tab's X; the plugin asks the user if it likes, then closeWorkspace */
    void* user;
} AeWorkspaceDesc;

typedef struct AeEntitySessionDesc {
    uint32_t structSize;
    /* An Entity Editor opened `entityPath` (UTF-8, an absolute path). The plugin may set its slot and add tabs now or
     * later, until onClosed. */
    void (*onOpened)(void* user, AeEntitySession session, const char* entityPath);
    void (*onClosed)(void* user, AeEntitySession session);
    void* user;
} AeEntitySessionDesc;

typedef struct AeWindowsService {
    AeServiceHeader header;

    AeWindow (*createWindow)(const AeHost* host, const AeWindowDesc* desc);
    /* Closes without asking; onCloseRequested is not called. */
    AeResult (*closeWindow)(const AeHost* host, AeWindow window);
    AeResult (*focusWindow)(const AeHost* host, AeWindow window);
    AeResult (*setWindowTitle)(const AeHost* host, AeWindow window, const char* title, const char* tabName);
    AeResult (*setWindowDirty)(const AeHost* host, AeWindow window, int32_t dirty);
    AeResult (*setWindowMenus)(const AeHost* host, AeWindow window, const AeUiMenuItem* menus, uint32_t count);

    /* Entity Editors. A plugin has one registration. */
    AeResult (*registerEntitySessions)(const AeHost* host, const AeEntitySessionDesc* desc);
    /* A widget in the tab row after the entity's own tab (0: none). */
    AeResult (*setEntitySlot)(const AeHost* host, AeEntitySession session, AeWidget widget);
    /* Adds a tab and shows it. An id that is open already shows that tab and returns it. */
    AeWorkspace (*addWorkspace)(const AeHost* host, AeEntitySession session, const AeWorkspaceDesc* desc);
    AeResult (*closeWorkspace)(const AeHost* host, AeWorkspace workspace);
    AeResult (*setWorkspaceDirty)(const AeHost* host, AeWorkspace workspace, int32_t dirty);

    /* An entry in the editor's menu bar, by path ("Tools/Pose Drive/Open Documentation"). Removed when the plugin
     * unloads. */
    AeResult (*addMenuItem)(const AeHost* host, const char* path, const char* shortcut, const char* icon,
                            void (*invoke)(void* user), void* user);
} AeWindowsService;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* AE_WINDOWS_H */
