/* Copyright (c) 2026 Westward Studio. All Rights Reserved. */

#ifndef AE_RAGDOLL_H
#define AE_RAGDOLL_H

/*
 * ae.ragdoll.v1 -- what a plugin may do to a character's ragdoll in the running world: hand the body to the physics,
 * let it stand back up, or give it back to the animation at once. A takedown that ends with the victim falling uses it.
 *
 * A character is named as `ae.character.v1` names it, `(generation << 32) | index`. Its ragdoll is the Ragdoll3D on the
 * character itself or the first one below it (a character's ragdoll usually sits under its skeleton). A character without
 * a ragdoll answers AE_ERR_NOT_FOUND to everything but `hasRagdoll`, which answers 0.
 *
 * Call it where the engine runs gameplay, on the thread that does. Nothing here blocks.
 */

#include "ae_plugin_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AE_SERVICE_RAGDOLL "ae.ragdoll.v1"
#define AE_CAPABILITY_RAGDOLL_CONTROL "ae.ragdoll.control"

typedef struct AeRagdollRequest {
    uint32_t structSize;
    /* 0: the body goes limp (simulating); non-zero: powered, its joints still try to hold the animated pose. */
    int32_t powered;
    /* An extra velocity for the whole body, metres per second, on top of what it had from its animation. Finite and at
     * most 100 m/s in length, else the request is refused. */
    float velocity[3];
} AeRagdollRequest;

typedef struct AeRagdollState {
    uint32_t structSize;
    /* Non-zero while the body is simulating or standing back up. */
    int32_t active;
    /* Non-zero when it is active and the simulation has come to rest. */
    int32_t atRest;
} AeRagdollState;

typedef struct AeRagdollService {
    AeServiceHeader header;

    /* 1 when the character exists and has a ragdoll, else 0. */
    uint32_t (*hasRagdoll)(const AeHost* host, uint64_t entity);
    /* AE_OK; AE_ERR_INVALID_ARGUMENT for a null or malformed request; AE_ERR_NOT_FOUND without a ragdoll;
     * AE_ERR_FAILED when the ragdoll cannot start (no skeleton it can simulate). */
    AeResult (*activate)(const AeHost* host, uint64_t entity, const AeRagdollRequest* request);
    /* The fallen body blends back into the animation and stands up. AE_ERR_FAILED when nothing is simulating. */
    AeResult (*recover)(const AeHost* host, uint64_t entity);
    /* The animation takes the skeleton back at once. AE_ERR_FAILED when it was not simulating. */
    AeResult (*release)(const AeHost* host, uint64_t entity);
    AeResult (*state)(const AeHost* host, uint64_t entity, AeRagdollState* out);
} AeRagdollService;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* AE_RAGDOLL_H */
