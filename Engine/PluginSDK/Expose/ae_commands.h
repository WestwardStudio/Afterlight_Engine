/* Copyright (c) 2026 Westward Studio. All Rights Reserved. */

#ifndef AE_COMMANDS_H
#define AE_COMMANDS_H

/*
 * ae.commands.v1 -- named commands a plugin offers to the game. A plugin that runs something on its own clock (two
 * characters in a takedown) needs a way for gameplay to start, stop and ask about it; this is that way. The plugin
 * registers a command under a name, and the engine's side calls it by name (a script or blueprint bridge, or game code,
 * through `PluginRuntime::InvokePluginCommand`). Nothing in the plugin's own API is visible to the game any other way.
 *
 * A command takes one UTF-8 JSON text (its arguments, an object) and answers one UTF-8 JSON text (an object; by habit
 * `{"ok":true,...}` or `{"ok":false,"error":"..."}`). The answer is copied out as `ae.graph.v1` copies text: into
 * `buffer` (NUL-terminated, cut to `capacity`), and the return value is the size it needs, NUL included; the host calls
 * again at once, with the same arguments and a bigger buffer, when it was too small, so a handler must answer the
 * same twice (`ae::RegisterCommand` in ae_plugin.hpp keeps the answer for that retry, so the handler itself runs once).
 * A handler that returns 0 has failed; the caller then sees an error answer.
 *
 * Names are "plugin.command": lower case letters, digits, '.', '-', '_', 3 to 96 characters, and begin with the id of
 * the plugin that registers them (a plugin cannot take another's names). Commands run on the thread that runs gameplay
 * and must return quickly. At most 64 per plugin; the host removes a plugin's commands when it unloads.
 */

#include "ae_plugin_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AE_SERVICE_COMMANDS "ae.commands.v1"
#define AE_CAPABILITY_RUNTIME_COMMANDS "ae.runtime.commands"

typedef uint32_t (*AeCommandFn)(void* user, const char* argumentsJson, char* buffer, uint32_t capacity);

typedef struct AeCommandsService {
    AeServiceHeader header;

    /* AE_OK; AE_ERR_INVALID_ARGUMENT for a bad name, one that does not begin with the plugin's id, or no handler;
     * AE_ERR_BUSY for a name already taken or the limit; AE_ERR_DENIED without the capability;
     * AE_ERR_SHUTTING_DOWN while unloading. */
    AeResult (*registerCommand)(const AeHost* host, const char* name, AeCommandFn handler, void* user);
    /* AE_OK; AE_ERR_NOT_FOUND for a name that is not this plugin's. */
    AeResult (*unregisterCommand)(const AeHost* host, const char* name);
} AeCommandsService;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* AE_COMMANDS_H */
