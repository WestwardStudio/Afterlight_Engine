/* Copyright (c) 2026 Westward Studio. All Rights Reserved. */

#ifndef AE_UPDATE_H
#define AE_UPDATE_H

/*
 * ae.update.v1 -- a call once a frame while the game simulates. A plugin that runs something over time (two characters
 * in a takedown, a pair in a hug) needs a clock the graph's per-character steps cannot give it: this is that clock.
 *
 * `callback(user, deltaSeconds)` runs on the thread that runs gameplay, once per rendered frame while the simulation is
 * running (not paused, not in an editor that is only posing), before the animation of that frame is evaluated, so what
 * the callback asks of a character (`ae.character.v1`) shows in the same frame. `deltaSeconds` is the frame's simulated
 * time (scaled by the simulation speed), finite and 0 or more. Callbacks run in the order they were registered.
 *
 * A callback may register or unregister callbacks, its own included; a callback unregistered during a frame does not
 * run later in that frame. It must return quickly and must not block. At most 32 callbacks per plugin. The host removes
 * every callback of a plugin when the plugin unloads, before the library goes.
 */

#include "ae_plugin_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AE_SERVICE_UPDATE "ae.update.v1"
#define AE_CAPABILITY_RUNTIME_UPDATE "ae.runtime.update"

typedef void (*AeUpdateFn)(void* user, float deltaSeconds);

typedef struct AeUpdateService {
    AeServiceHeader header;

    /* AE_OK and a handle (not 0) in `handle`; AE_ERR_INVALID_ARGUMENT for no callback or no handle pointer;
     * AE_ERR_BUSY at the limit; AE_ERR_DENIED without the capability; AE_ERR_SHUTTING_DOWN while unloading. */
    AeResult (*registerUpdate)(const AeHost* host, AeUpdateFn callback, void* user, uint64_t* handle);
    /* AE_OK; AE_ERR_NOT_FOUND for a handle that is not this plugin's (or was already removed). */
    AeResult (*unregisterUpdate)(const AeHost* host, uint64_t handle);
} AeUpdateService;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* AE_UPDATE_H */
