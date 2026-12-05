/* Copyright (c) 2026 Westward Studio. All Rights Reserved. */

#ifndef AE_ASSETS_H
#define AE_ASSETS_H

/*
 * ae.assets.v1 - asset types and project files.
 *
 * Capability: "ae.editor.assets". Editor only. UI thread only.
 *
 * A plugin registers an asset type of its own (a file extension, a name, a place in the + Add menu); the editor then
 * lists those files in the Asset Table with the type's name, offers "Create" in the Add menu, and calls the plugin when
 * the user opens one. It can also ask which files the project holds and where an asset's file is.
 *
 * Paths are UTF-8, absolute unless a function says otherwise.
 */

#include "ae_plugin_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AE_SERVICE_ASSETS "ae.assets.v1"
#define AE_CAPABILITY_EDITOR_ASSETS "ae.editor.assets"

typedef struct AeAssetTypeDesc {
    uint32_t structSize;
    /* With the dot, lower case: ".aeposedb". */
    const char* extension;
    /* What the Add menu and the Asset Table show: "Pose Database". */
    const char* label;
    /* The + Add submenu the entry goes under ("Animation"); NULL puts it at the top level. */
    const char* addGroup;
    /* Writes a new, valid asset at `absolutePath`. Return AE_OK on success. */
    AeResult (*create)(void* user, const char* absolutePath);
    /* The user opened `absolutePath` (double click, Open). Return AE_OK when the plugin took it. */
    AeResult (*open)(void* user, const char* absolutePath);
    void* user;
} AeAssetTypeDesc;

/* Called once per file. `relativePath` is from the project's content root. */
typedef void (*AeProjectFileFn)(void* user, const char* relativePath, uint64_t guid);

typedef struct AeAssetsService {
    AeServiceHeader header;

    /* Registers an asset type. AE_ERR_INVALID_ARGUMENT for a malformed extension or a missing callback, AE_ERR_BUSY
     * when the extension is taken. The type goes away when the plugin unloads. */
    AeResult (*registerAssetType)(const AeHost* host, const AeAssetTypeDesc* type);

    /* The project's content root. Copies it to `buffer` (NUL-terminated, cut to `capacity`) and returns the size it
     * needs, NUL included; 0 when no project is open. */
    uint32_t (*copyContentRoot)(const AeHost* host, char* buffer, uint32_t capacity);

    /* Calls `callback` for every registered file of the project with this extension (NULL: every file). Returns how
     * many it called it for. */
    uint32_t (*listFiles)(const AeHost* host, const char* extension, AeProjectFileFn callback, void* user);

    /* The file of an asset, by its GUID: copied like `copyContentRoot`; 0 when the GUID is unknown. */
    uint32_t (*resolveGuid)(const AeHost* host, uint64_t guid, char* buffer, uint32_t capacity);

    /* The payload of an engine asset file (a `.ae*` envelope: `.aeanimlib`, or the plugin's own type), copied to
     * `data`. Returns the payload's size; 0 when the file is missing, is not an envelope of `kind`, or is empty. Only
     * what fits in `capacity` is copied: call again with a bigger buffer when the size is larger. */
    uint32_t (*readAssetFile)(const AeHost* host, const char* absolutePath, uint32_t kind, uint8_t* data, uint32_t capacity);
    /* Writes `data` as the payload of an envelope of `kind` at `absolutePath` (whole, or not at all). Only a file of
     * an asset type this plugin registered may be written: AE_ERR_DENIED for any other. */
    AeResult (*writeAssetFile)(const AeHost* host, const char* absolutePath, uint32_t kind, const uint8_t* data, uint32_t size);
} AeAssetsService;

/* The kind numbers of asset files a plugin meets (the `kind` of read/writeAssetFile). */
#define AE_ASSET_KIND_ANIMATION_LIBRARY 14u /* `.aeanimlib`: JSON payload "ae-animation-library-v1" */
#define AE_ASSET_KIND_POSE_DATABASE 20u     /* `.aeposedb` */

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* AE_ASSETS_H */
