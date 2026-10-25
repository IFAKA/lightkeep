/*
 * eco_fit.h - the body model's rules (checks/hal_bodies.c evolves each land's kinds by them; eco.c moves a live cell's
 * kinds by them): what a body trait can eat in a land and what kills it there. Static functions: included by those two.
 * Roles: R_SMALL (the trait 0 dig .. 1 hop), R_BIG (0 root .. 0.5 run .. 1 browse), R_HUNT (0 pursue .. 1 stalk).
 */
#ifndef LK_ECO_FIT_H
#define LK_ECO_FIT_H
#include <math.h>
enum { R_SMALL, R_BIG, R_HUNT, NR };
enum { OFF_PRED = 1, OFF_WINTER = 2, OFF_COVER = 4, OFF_ROOTS = 8 };   /* a cause switched off (build/bodies' controls) */

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

typedef struct { float T, prod, W, wet; } env_t;   /* tree cover, growth, winter, wet (each 0..1) */

/* A land's climate back from its home (kinds.c kind_home: c = (170 - t) * 15 / 140, w = (m - 60) * 15 / 140) and
 * what grows there (climate.c tree_share: no trees past the tree line nor in a hot desert, more the wetter). */
static inline env_t env_of(int c, int w, int off)
{
    env_t e;
    float t = 170.0f - (float)c * 140.0f / 15.0f, m = 60.0f + (float)w * 140.0f / 15.0f;
    float s = 0;
    if (!(t < 40 || (t > 145 && m < 110))) { s = clampf((m - 40) * 64 / 130, 0, 80); if (t < 48) s /= 2; }
    e.T = off & OFF_COVER ? 0 : s / 80;
    e.prod = clampf((t - 30) / 90, 0.1f, 1) * clampf(0.3f + m / 200, 0, 1);
    e.W = off & OFF_WINTER ? 0 : clampf((110 - t) / 80, 0, 1);
    e.wet = (float)w / 15;
    return e;
}

static inline float bump(float d, float s) { return expf(-d * d / (2 * s * s)); }

/* What a trait x can eat here (its carrying capacity) and its deaths by its way of life; pred: the hunters, 1 the
   land's usual; roots: the forest floor's roots and fungi, 1 the usual. */
static inline void role_fit(int r, const env_t *e, float pred, float roots, float x, float *K, float *mort)
{
    float open = 1 - e->T;
    if (r == R_SMALL) {
        *K = e->prod;
        *mort = x * e->W * 0.5f * (1 - 0.6f * e->T)              /* a hopper feeds all winter (twigs above the snow help) */
              + x * 0.05f                                       /* no burrow against the weather */
              + (1 - x) * (0.15f * e->wet * e->wet               /* a burrow floods */
                           + pred * open * 0.3f                  /* a digger caught away from it in the open */
                           + e->T * 0.1f);                       /* roots in the way */
    } else if (r == R_BIG) {
        float gr = e->prod * open * 0.8f, br = e->prod * 4 * e->T * (1 - e->T) * 0.6f,
              rr = roots * e->prod * e->T * e->wet * 0.8f;
        *K = gr * bump(x - 0.5f, 0.2f) + br * bump(x - 1, 0.2f) + rr * bump(x, 0.2f);
        *mort = 0;
    } else {
        *K = e->prod * (open * bump(x, 0.25f) + e->T * bump(x - 1, 0.25f));
        *mort = 0;
    }
    *K += 1e-4f;
}

#endif
