/* Copyright (c) 2026 Westward Studio. All Rights Reserved. */

#ifndef AE_PLUGIN_ABI_H
#define AE_PLUGIN_ABI_H

/*
 * Afterlight Engine - native plugin ABI, version 3.
 *
 * A plugin is a shared library (.so / .dll / .dylib) that exports ONE C symbol, AeNativePluginEntry, returning a
 * pointer to a static AePluginDescriptor. The host calls descriptor->initialize(host) once, and shutdown(host) once
 * before the library is closed.
 *
 * Everything that crosses this boundary is plain C: fixed-width integers, pointers, structs of function pointers.
 * No C++ types, no exceptions, no ownership transfer through the standard library. Every struct starts with its own
 * size, so either side can grow a struct by appending fields; a reader checks `structSize` before it touches a
 * field that was added later.
 *
 * The engine's services (assets, windows, widgets, graph nodes, ...) are tables of function pointers found by
 * name through `AeHost::getService`. A service id carries its MAJOR version ("ae.assets.v1"); a table grows by
 * appending, and its first member is an AeServiceHeader, so a plugin reads only what `structSize` says is there.
 * What a plugin may find is decided by the capabilities its descriptor declares.
 *
 * Threading: unless a function says otherwise, call the host from the thread that called `initialize` (the
 * editor's UI thread). `log`, `allocate`, `deallocate` and `monotonicTimeNs` are safe from any thread.
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AE_PLUGIN_ABI_VERSION 3u

/* The engine protocol a plugin's `requiredEngineProtocol` names. */
#define AE_ENGINE_PROTOCOL_VERSION 1u

typedef int32_t AeResult;
#define AE_OK 0
#define AE_ERR_INVALID_ARGUMENT 1
#define AE_ERR_NOT_FOUND 2
#define AE_ERR_UNSUPPORTED 3
#define AE_ERR_DENIED 4 /* the plugin did not declare the capability the call needs */
#define AE_ERR_FAILED 5
#define AE_ERR_BUSY 6
#define AE_ERR_WRONG_THREAD 7
#define AE_ERR_SHUTTING_DOWN 8

#define AE_LOG_TRACE 0
#define AE_LOG_INFO 1
#define AE_LOG_WARNING 2
#define AE_LOG_ERROR 3

/* UTF-8 text with a length; not necessarily NUL-terminated. */
typedef struct AeStringView {
    const char* data;
    uint32_t size;
} AeStringView;

/* The first member of every service table. */
typedef struct AeServiceHeader {
    uint32_t structSize; /* size of the whole table the host filled in */
    uint32_t version;    /* the minor version: grows when fields are appended */
} AeServiceHeader;

typedef struct AeHost AeHost;

struct AeHost {
    uint32_t structSize;
    uint32_t abiVersion;
    void* context;        /* the host's own; a plugin never touches it */
    const char* pluginId; /* the plugin this table was made for; valid until `shutdown` returns */

    void (*log)(const AeHost* host, int32_t level, const char* category, const char* message);
    void* (*allocate)(const AeHost* host, size_t size, size_t alignment);
    void (*deallocate)(const AeHost* host, void* pointer, size_t alignment);
    uint64_t (*monotonicTimeNs)(const AeHost* host);

    /* The service table named `serviceId`, or NULL when the engine has none by that id or the plugin did not declare
     * the capability the service needs (the host logs which). The table lives until the plugin is unloaded. */
    const void* (*getService)(const AeHost* host, const char* serviceId);

    /* Runs `callback(user)` when the plugin is unloaded, after `shutdown`, last registered first, while the library is
     * still mapped. Services use it to release what they made for the plugin; a plugin may use it too. Call from the
     * thread that called `initialize`. */
    AeResult (*onUnload)(const AeHost* host, void (*callback)(void* user), void* user);
};

typedef struct AePluginDescriptor {
    uint32_t abiVersion; /* AE_PLUGIN_ABI_VERSION. Always the first member. */
    uint32_t structSize;
    const char* pluginId; /* "vendor.name": lower case letters, digits, '.', '-', '_' */
    const char* displayName;
    uint16_t versionMajor;
    uint16_t versionMinor;
    uint16_t versionPatch;
    uint16_t reserved;
    uint32_t requiredEngineProtocol; /* AE_ENGINE_PROTOCOL_VERSION */
    const char* const* capabilityIds;
    uint32_t capabilityCount;
    /* Return 0 for success; anything else fails the load (the host rolls back everything the plugin registered). */
    int32_t (*initialize)(const AeHost* host);
    void (*shutdown)(const AeHost* host);
} AePluginDescriptor;

#define AE_NATIVE_PLUGIN_ENTRY_SYMBOL "AeNativePluginEntry"
typedef const AePluginDescriptor* (*AeNativePluginEntryFn)(void);

#if defined(_WIN32)
#define AE_PLUGIN_EXPORT __declspec(dllexport)
#else
#define AE_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* AE_PLUGIN_ABI_H */
