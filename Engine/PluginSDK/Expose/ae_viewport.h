/* Copyright (c) 2026 Westward Studio. All Rights Reserved. */

#ifndef AE_VIEWPORT_H
#define AE_VIEWPORT_H

/*
 * ae.viewport.v1 - a 3D view in a plugin's panel.
 *
 * Capability: "ae.editor.viewport". Editor only. UI thread only.
 *
 * A view is a widget (put it in a parent with ae.ui.v1) that shows a studio world of its own with a camera the user
 * orbits: the level is never touched. The plugin says what to draw (bones and lines, in world space, metres) and the editor
 * renders it while the view is on screen. The camera, grid and lighting are the editor's.
 */

#include "ae_plugin_abi.h"
#include "ae_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AE_SERVICE_VIEWPORT "ae.viewport.v1"
#define AE_CAPABILITY_EDITOR_VIEWPORT "ae.editor.viewport"

typedef struct AeViewBone {
    float head[3];
    float tail[3];
    int32_t hasColor; /* otherwise the editor's bone look */
    float color[3];   /* 0..1 */
} AeViewBone;

/* A depth-tested line overlay, independent of skeleton bones. */
typedef struct AeViewLine {
    float from[3];
    float to[3];
    float color[3]; /* 0..1 */
    float width;   /* pixels */
} AeViewLine;

typedef struct AeViewportService {
    AeServiceHeader header;

    /* A new view, as a widget handle of ae.ui.v1 (0 when the editor cannot show one). Released like any widget; its
     * world closes with the widget. */
    AeWidget (*createView)(const AeHost* host);
    /* What the view draws from now on (copied). */
    AeResult (*setBones)(const AeHost* host, AeWidget view, const AeViewBone* bones, uint32_t count);
    /* Frames `focus` (metres) at `radius` on the next render. */
    AeResult (*frame)(const AeHost* host, AeWidget view, const float* focus, float radius);
    /* Since table version 2. Replaces the previous lines; count 0 clears them. */
    AeResult (*setLines)(const AeHost* host, AeWidget view, const AeViewLine* lines, uint32_t count);
} AeViewportService;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* AE_VIEWPORT_H */
