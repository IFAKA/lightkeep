/*
 * marker.c - the guide's marker: where on the screen it sits (pure, no game state, so a driver can test it).
 * The target in the free box (marker.h) is marked where it is; a target off the screen, behind the player, above
 * or below is pinned to the box's edge on the line from the eye's centre toward it, and says which way it lies.
 */
#include "marker.h"

#define HALF_W (MK_W / 2)
#define HALF_H (MK_H / 2)

void marker_cam(mk_cam_t *c, float sy, float cy, float sp, float cp, float th)
{
    c->fx = cy * cp; c->fy = sp; c->fz = sy * cp;
    c->rx = -sy; c->rz = cy;
    c->ux = -cy * sp; c->uy = cp; c->uz = -sy * sp;
    c->th = th;
    c->tv = th * (float)MK_H / (float)MK_W;
}

static int way16(float a, float b)                  /* a screen direction (right, down) as 16ths clockwise from up */
{
    static const float sn[16] = {0.f, .3827f, .7071f, .9239f, 1.f, .9239f, .7071f, .3827f, 0.f, -.3827f, -.7071f, -.9239f, -1.f, -.9239f, -.7071f, -.3827f};
    int best = 0;
    float most = -1e30f;
    for (int k = 0; k < 16; k++) {
        float s = sn[k], c = sn[(k + 4) & 15];       /* sine and cosine of k * 22.5 degrees */
        float dot = s * a - c * b;
        if (dot > most) { most = dot; best = k; }
    }
    return best;
}

void marker_place(const mk_cam_t *c, float dx, float dy, float dz, marker_t *m)
{
    float zc = dx * c->fx + dy * c->fy + dz * c->fz;
    float rc = dx * c->rx + dz * c->rz;
    float uc = dx * c->ux + dy * c->uy + dz * c->uz;
    float a = rc / c->th * (float)HALF_W, b = -uc / c->tv * (float)HALF_H;   /* the screen direction from its centre (what the divide by zc scales, not turns) */
    if (zc > 0.3f) {
        float px = HALF_W + a / zc, py = HALF_H + b / zc;
        if (px >= MK_X0 && px <= MK_X1 && py >= MK_Y0 && py <= MK_Y1) {
            m->x = (int16_t)(px + 0.5f); m->y = (int16_t)(py + 0.5f);
            m->in = true; m->edge = 0; m->way = -1;
            return;
        }
    }
    if (a < 1e-3f && a > -1e-3f && b < 1e-3f && b > -1e-3f) a = 1.0f;     /* straight behind: either side will do */
    float t = 1e30f, t2;
    if (a > 0) t = ((float)MK_X1 - HALF_W) / a; else if (a < 0) t = ((float)MK_X0 - HALF_W) / a;
    if (b > 0) t2 = ((float)MK_Y1 - HALF_H) / b; else if (b < 0) t2 = ((float)MK_Y0 - HALF_H) / b; else t2 = 1e30f;
    if (t2 < t) t = t2;
    float px = HALF_W + a * t, py = HALF_H + b * t;
    m->x = (int16_t)(px + 0.5f); m->y = (int16_t)(py + 0.5f);
    m->in = false;
    m->edge = (uint8_t)((m->x <= MK_X0 ? MK_L : 0) | (m->x >= MK_X1 ? MK_R : 0) | (m->y <= MK_Y0 ? MK_U : 0) | (m->y >= MK_Y1 ? MK_D : 0));
    m->way = (int8_t)way16(a, b);
}
