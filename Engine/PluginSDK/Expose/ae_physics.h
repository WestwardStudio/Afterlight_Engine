/* Copyright (c) 2026 Westward Studio. All Rights Reserved. */

#ifndef AE_PHYSICS_H
#define AE_PHYSICS_H

/*
 * ae.physics.v1 -- read-only questions a plugin can ask of the world's colliders: a ray, a swept sphere and a swept
 * capsule. It is a runtime service: the editor's play session and a shipped game offer it, and it answers for the world
 * that is running. Nothing here changes the world.
 *
 * Every query returns 1 and fills `hit` when it hit something within `maxDistance`, and 0 when it hit nothing or the
 * input is unusable (a non-finite number, a zero direction, a negative distance or radius, no world bound). `direction`
 * need not be a unit vector; the service normalizes it, so distances are in metres. `layerMask` is tested against each
 * collider's collision layer (`(layer & mask) != 0`). Call it where the engine runs gameplay (an animation graph step,
 * a plugin update), as the engine's own queries are called; a plugin must not keep the pointers it is given.
 *
 * Accuracy follows the engine's own: rays are exact against boxes, spheres and capsules; a sphere cast is exact against
 * sphere and capsule colliders and conservative (the box's world bounds, widened) against the others; a capsule cast
 * is conservative against all of them. A hit from a conservative cast says so in `flags`.
 */

#include "ae_plugin_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AE_SERVICE_PHYSICS "ae.physics.v1"
#define AE_CAPABILITY_PHYSICS_QUERY "ae.physics.query"

/* AePhysicsHit.flags */
#define AE_PHYSICS_HIT_CONSERVATIVE 1u /* the target was approximated by its widened world bounds */
#define AE_PHYSICS_HIT_STARTED_INSIDE 2u /* the query began inside the target: `normal` is zero */

typedef struct AePhysicsHit {
    /* The entity hit: (generation << 32) | index. */
    uint64_t entity;
    /* Where the ray touched the target; for a cast, the centre of the swept shape at first contact. */
    float point[3];
    /* Unit vector pointing out of the target; zero when the query started inside it. */
    float normal[3];
    /* Metres from the origin along the direction. */
    float distance;
    uint32_t flags;
} AePhysicsHit;

typedef struct AePhysicsService {
    AeServiceHeader header;

    uint32_t (*raycast)(const AeHost* host, const float origin[3], const float direction[3], float maxDistance,
                        uint32_t layerMask, AePhysicsHit* hit);

    /* A sphere of `radius` swept from `origin` along `direction`. */
    uint32_t (*sphereCast)(const AeHost* host, const float origin[3], const float direction[3], float radius,
                           float maxDistance, uint32_t layerMask, AePhysicsHit* hit);

    /* A capsule of `radius` and total `height` (the world's up axis) whose centre is swept from `origin`. */
    uint32_t (*capsuleCast)(const AeHost* host, const float origin[3], const float direction[3], float radius,
                            float height, float maxDistance, uint32_t layerMask, AePhysicsHit* hit);
} AePhysicsService;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* AE_PHYSICS_H */
