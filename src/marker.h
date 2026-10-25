/*
 * marker.h - where the guide's marker sits on the screen (marker.c, pure: numbers in, numbers out).
 * Included by lightkeep.h; the test driver checks/hal_marker.c includes it alone.
 */
#ifndef LK_MARKER_H
#define LK_MARKER_H

#include <stdbool.h>
#include <stdint.h>

/* The free box (PLAN.md 18): the icon's centre stays inside it, so it never covers the toast band at the top
   or the hearts, hotbar and hand at the bottom. The screen is 320 x 240; the eye looks at (160, 120). */
#define MK_X0 16
#define MK_X1 304
#define MK_Y0 52
#define MK_Y1 162
#define MK_W  320
#define MK_H  240

enum { MK_L = 1, MK_R = 2, MK_U = 4, MK_D = 8 };   /* the edges a pinned marker sits on (two in a corner) */

typedef struct {                            /* the renderer's camera (render.c cam_setup): forward, right, up, and tan of half the view */
    float fx, fy, fz, rx, rz, ux, uy, uz, th, tv;
} mk_cam_t;

typedef struct {
    int16_t x, y;                           /* the icon's centre, in the view */
    bool    in;                             /* on the target itself (else pinned to an edge) */
    uint8_t edge;                           /* MK_L | MK_R | MK_U | MK_D it sits on (0 when in) */
    int8_t  way;                            /* toward the target, 0 = up, clockwise in 16ths; -1 when in */
} marker_t;

/* The camera from the sines and cosines of yaw and pitch and the lens (tan of half the width), as cam_setup does. */
void marker_cam(mk_cam_t *c, float sy, float cy, float sp, float cp, float th);
/* The target at (dx, dy, dz) from the eye, in blocks. */
void marker_place(const mk_cam_t *c, float dx, float dy, float dz, marker_t *m);

#endif /* LK_MARKER_H */
