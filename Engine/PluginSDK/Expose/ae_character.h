/* Copyright (c) 2026 Westward Studio. All Rights Reserved. */

#ifndef AE_CHARACTER_H
#define AE_CHARACTER_H

/*
 * ae.character.v1 -- what a plugin may do to a character in the running world: play a clip on it and put it somewhere.
 * It is a runtime service for plugins that act on characters from outside their graphs (two characters in a takedown,
 * a pair in a hug), so a character needs no node and no clip of its own for what the plugin asks.
 *
 * A character is an entity with a transform and an animation graph (any graph, even a bare one). Entities are named as
 * `ae.physics.v1` names them, `(generation << 32) | index`, so a plugin gets them from a ray hit or from the game.
 *
 * Call it where the engine runs gameplay (an animation graph step, a plugin update), on the thread that does; a plugin
 * must not keep a pointer it is given. Nothing here blocks or allocates for long.
 *
 * Playing a clip: the clip is the asset guid of an animation clip. It is played on its own clock over whatever the
 * character's graph shows, mixed in over `fadeSeconds`, and conformed to the character's skeleton the way a graph's own
 * clips are, so any humanoid plays a clip made for another. The request is taken at the character's next animation step.
 * Asking again for the clip that plays is a seek (where in it, how fast) that keeps its weight; asking for another one
 * fades it in from the graph's pose. `releaseClip` fades the character back to its graph.
 *
 * Posing: `yaw` is the direction the character faces, measured from +Z toward +X (0 faces +Z, pi/2 faces +X), and the
 * position is in metres in the world. Setting a pose is a teleport (no smoothing across it) and keeps the character
 * upright, so it turns only about +Y. It refuses a character that has a parent (its pose is then the parent's to give).
 * A character a physics or movement system drives is moved by that system again on its next step: stop it first.
 */

#include "ae_plugin_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AE_SERVICE_CHARACTER "ae.character.v1"
#define AE_CAPABILITY_CHARACTER_CONTROL "ae.character.control"

typedef struct AeCharacterPose {
    uint32_t structSize;
    float position[3];
    float yaw; /* radians, from +Z toward +X */
} AeCharacterPose;

typedef struct AeCharacterClipRequest {
    uint32_t structSize;
    uint64_t clip; /* an animation clip's asset guid; not 0 */
    double timeSeconds; /* where in the clip to be, 0 or more */
    float speed;        /* -16 to 16 */
    int32_t loop;
    float fadeSeconds; /* the mix-in time when the clip starts, 0 to 60 (0: at once) */
} AeCharacterClipRequest;

typedef struct AeCharacterClipState {
    uint32_t structSize;
    int32_t active;  /* a clip is playing, is being let go, or waits to start */
    int32_t atEnd;   /* a clip that does not loop has played to its end */
    uint64_t clip;   /* the clip, 0 when none */
    double timeSeconds;
    float weight;    /* how much of the pose is the clip's, 0 to 1 */
} AeCharacterClipState;

typedef struct AeCharacterService {
    AeServiceHeader header;

    /* 1 when the entity is alive and is a character (a transform and an animation graph), else 0. */
    uint32_t (*isCharacter)(const AeHost* host, uint64_t entity);

    /* AE_OK; AE_ERR_NOT_FOUND for no such character; AE_ERR_INVALID_ARGUMENT for a null pointer. */
    AeResult (*pose)(const AeHost* host, uint64_t entity, AeCharacterPose* out);
    /* AE_ERR_INVALID_ARGUMENT for a pose that is not finite or is farther than 1,000,000 m from the origin;
     * AE_ERR_UNSUPPORTED for a character with a parent; AE_ERR_FAILED when the world refuses the placement. */
    AeResult (*setPose)(const AeHost* host, uint64_t entity, const AeCharacterPose* pose);

    /* AE_ERR_INVALID_ARGUMENT for a request out of range (see AeCharacterClipRequest) or a null pointer. */
    AeResult (*playClip)(const AeHost* host, uint64_t entity, const AeCharacterClipRequest* request);
    /* Fades the played clip out over `fadeSeconds` (0 to 60; 0: at once). AE_OK also when nothing plays. */
    AeResult (*releaseClip)(const AeHost* host, uint64_t entity, float fadeSeconds);
    AeResult (*clipState)(const AeHost* host, uint64_t entity, AeCharacterClipState* out);
} AeCharacterService;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* AE_CHARACTER_H */
