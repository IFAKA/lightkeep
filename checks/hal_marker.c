/* hal_marker.c - the guide's marker (games/lightkeep/marker.c): where the one marker sits on the screen.
 * Puts a target at set places (front, left, right, behind, high, low, near, far; level and with the head pitched)
 * and proves, by arithmetic written here and not taken from marker.c: a target in view is marked on its own
 * pixel (inside the free box), any other is pinned to the box's edge it lies toward (never over the toast band,
 * the hearts, the hotbar), the way it points is the way to turn, and a sweep of 200,000 random targets
 * holds all of it. Then three deliberately wrong rules (no clamp, left and right swapped, pitch ignored)
 * are run through the same checks and each must FAIL them.
 *
 * usage: build/marker   (exit status 1 on a failure, or when a wrong rule passes)
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "../games/lightkeep/marker.h"

#define TH 0.70f
typedef void (*place_fn)(float yaw, float pitch, float dx, float dy, float dz, marker_t *m);

static void real(float yaw, float pitch, float dx, float dy, float dz, marker_t *m)
{
    mk_cam_t c;
    marker_cam(&c, sinf(yaw), cosf(yaw), sinf(pitch), cosf(pitch), TH);
    marker_place(&c, dx, dy, dz, m);
}
static void wrong_noclamp(float yaw, float pitch, float dx, float dy, float dz, marker_t *m)   /* pinned ones left off the box */
{
    real(yaw, pitch, dx, dy, dz, m);
    if (!m->in) { m->x = (int16_t)(m->x < 160 ? m->x - 40 : m->x + 40); m->y = (int16_t)(m->y < 120 ? m->y - 40 : m->y + 40); }
}
static void wrong_swap(float yaw, float pitch, float dx, float dy, float dz, marker_t *m)       /* left and right swapped when pinned */
{
    real(yaw, pitch, dx, dy, dz, m);
    if (!m->in) { m->x = (int16_t)(MK_W - m->x); m->way = (int8_t)((16 - m->way) & 15); m->edge = (uint8_t)((m->edge & 12) | (m->edge & MK_L ? MK_R : 0) | (m->edge & MK_R ? MK_L : 0)); }
}
static void wrong_nopitch(float yaw, float pitch, float dx, float dy, float dz, marker_t *m)    /* the camera's pitch left out */
{
    (void)pitch;
    real(yaw, 0.0f, dx, dy, dz, m);
}

static int checks, fails, quiet;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; if (!quiet) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

/* The truth, worked out by angles (not by marker.c's vectors): the target's screen pixel, or none (behind). */
static int truth(float yaw, float pitch, float dx, float dy, float dz, float *px, float *py)
{
    float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
    float f = dx * cy + dz * sy;                         /* along the heading, level */
    float r = -dx * sy + dz * cy;                        /* to the right */
    float zc = f * cp + dy * sp;                         /* along the look */
    float uc = -f * sp + dy * cp;                        /* up from the look */
    if (zc < 0.3f) return 0;
    *px = 160.0f + 160.0f * (r / zc) / TH;
    *py = 120.0f - 120.0f * (uc / zc) / (TH * 0.75f);
    return 1;
}

static float turn_cost(float yaw, float pitch, float dx, float dy, float dz)    /* the angle between the look and the target, in radians */
{
    float lx = cosf(yaw) * cosf(pitch), ly = sinf(pitch), lz = sinf(yaw) * cosf(pitch), n = sqrtf(dx * dx + dy * dy + dz * dz);
    float d = (lx * dx + ly * dy + lz * dz) / n;
    return acosf(d > 1 ? 1 : d < -1 ? -1 : d);
}

typedef struct { const char *name; float yaw, pitch, dx, dy, dz; int want; } cs_t;   /* want: 0 in view, else the edge bits */

static void one(place_fn fn, const cs_t *c)
{
    marker_t m;
    fn(c->yaw, c->pitch, c->dx, c->dy, c->dz, &m);
    CHECK(m.x >= MK_X0 && m.x <= MK_X1 && m.y >= MK_Y0 && m.y <= MK_Y1, "%s: the icon at %d,%d is outside the box", c->name, m.x, m.y);
    if (c->want == 0) {
        float px, py;
        CHECK(truth(c->yaw, c->pitch, c->dx, c->dy, c->dz, &px, &py), "%s: no truth", c->name);
        CHECK(m.in, "%s: should be marked on the target, was pinned (edge %d)", c->name, m.edge);
        CHECK(fabsf(px - m.x) <= 1.0f && fabsf(py - m.y) <= 1.0f, "%s: at %d,%d, the target is at %.1f,%.1f", c->name, m.x, m.y, px, py);
    } else {
        CHECK(!m.in, "%s: should be pinned, was on the target at %d,%d", c->name, m.x, m.y);
        CHECK(m.edge == c->want, "%s: edge %d, wanted %d", c->name, m.edge, c->want);
        if (c->want & MK_L) CHECK(m.x == MK_X0, "%s: x %d, not the left edge", c->name, m.x);
        if (c->want & MK_R) CHECK(m.x == MK_X1, "%s: x %d, not the right edge", c->name, m.x);
        if (c->want & MK_U) CHECK(m.y == MK_Y0, "%s: y %d, not the top edge", c->name, m.y);
        if (c->want & MK_D) CHECK(m.y == MK_Y1, "%s: y %d, not the bottom edge", c->name, m.y);
        /* the way: turning the view that way (left/right: the heading, up/down: the pitch) brings the target nearer to the middle */
        float w = (float)m.way * 0.39269908f, sx = sinf(w), sy = -cosf(w);       /* screen right, down */
        const float st = 0.05f;
        float before = turn_cost(c->yaw, c->pitch, c->dx, c->dy, c->dz);
        float after = turn_cost(c->yaw + st * sx, c->pitch - st * sy, c->dx, c->dy, c->dz);
        CHECK(after < before, "%s: way %d does not turn toward it (%.3f -> %.3f)", c->name, m.way, before, after);
    }
}

static void cases(place_fn fn)
{
    const int L = MK_L, R = MK_R, U = MK_U, D = MK_D;
    static const cs_t cs[] = {
        /* eye at the origin, yaw 0 = looking along +x, +z is the right hand */
        {"front 20",          0, 0,  20,   0,    0, 0},
        {"front, a bit right", 0, 0,  20,   0,   10, 0},
        {"front, a bit left",  0, 0,  20,   0,  -10, 0},
        {"left, out of view", 0, 0,   5,   0,  -20, L},
        {"right, out of view", 0, 0,  5,   0,   20, R},
        {"behind, left side", 0, 0, -20,   0,   -3, L},
        {"behind, right side", 0, 0, -20,   0,    3, R},
        {"behind, in line",   0, 0, -30,   0,    0, R},
        {"high 30 up",        0, 0,   5,  30,    0, U},
        {"low 30 down",       0, 0,   5, -30,    0, D},
        {"near, below the eye",0, 0,   4, -1.6f, 0, D},
        {"near, ahead",       0, 0,   4, -0.3f,  0, 0},
        {"far 300",           0, 0, 300,   0,    0, 0},
        {"far 300, high",     0, 0, 300,  30,   10, 0},
        {"far 300, very high",0, 0, 300, 120,    0, U},
        {"far 300, to the side",0, 0, 100,  0, -300, L},
        {"high left",         0, 0,   5,  30,  -20, U},
        {"low right",         0, 0,   5, -30,   20, D},
        {"turned 90 degrees, front", 1.5707963f, 0, 0, 0, 20, 0},
        {"turned 90 degrees, left", 1.5707963f, 0, 20, 0, 5, L},
        /* the head up 40 degrees: a target on the ground ahead is far below the view */
        {"pitched up, ground ahead", 0, 0.7f, 10, -1.6f, 0, D},
        {"pitched up, in the look", 0, 0.7f, 10, 8.4f, 0, 0},
        {"pitched down, sky ahead", 0, -0.7f, 10, 8.4f, 0, U},
        {"pitched down, at the feet", 0, -0.7f, 10, -8.4f, 0, 0},
        {"pitched down, behind", 0, -0.7f, -10, 0, 0, D},
    };
    for (size_t i = 0; i < sizeof cs / sizeof *cs; i++) one(fn, &cs[i]);
    /* a sweep: any target, any heading and pitch */
    srand(7);
    for (int i = 0; i < 200000; i++) {
        float yaw = ((float)rand() / 2147483647.0f - 0.5f) * 6.2831853f, pitch = ((float)rand() / 2147483647.0f - 0.5f) * 2.4f;
        float d = 1.0f + ((float)rand() / 2147483647.0f) * 400.0f;
        float a = ((float)rand() / 2147483647.0f) * 6.2831853f, e = (((float)rand() / 2147483647.0f) - 0.5f) * 2.4f;
        float dx = d * cosf(e) * cosf(a), dz = d * cosf(e) * sinf(a), dy = d * sinf(e);
        marker_t m;
        fn(yaw, pitch, dx, dy, dz, &m);
        float px, py;
        int vis = truth(yaw, pitch, dx, dy, dz, &px, &py);
        int inside = vis && px >= MK_X0 + 1 && px <= MK_X1 - 1 && py >= MK_Y0 + 1 && py <= MK_Y1 - 1, outside = !vis || px < MK_X0 - 1 || px > MK_X1 + 1 || py < MK_Y0 - 1 || py > MK_Y1 + 1;
        CHECK(m.x >= MK_X0 && m.x <= MK_X1 && m.y >= MK_Y0 && m.y <= MK_Y1, "sweep %d: icon %d,%d outside the box", i, m.x, m.y);
        if (inside) CHECK(m.in && fabsf(px - m.x) <= 1.5f && fabsf(py - m.y) <= 1.5f, "sweep %d: in view at %.1f,%.1f, marked %d,%d (in %d)", i, px, py, m.x, m.y, m.in);
        if (outside) {
            CHECK(!m.in && m.edge, "sweep %d: out of view but not pinned", i);
            float w = (float)m.way * 0.39269908f, sx = sinf(w), sy = -cosf(w), st = 0.05f;
            float b = turn_cost(yaw, pitch, dx, dy, dz), af = turn_cost(yaw + st * sx, pitch - st * sy, dx, dy, dz);
            if (vis) CHECK(af < b + 1e-6f, "sweep %d: way %d turns away (%.3f -> %.3f)", i, m.way, b, af);
            else CHECK(af < b + 0.03f, "sweep %d (behind): way %d turns away (%.3f -> %.3f)", i, m.way, b, af);
        }
        if (fails > 30) return;
    }
}

int main(void)
{
    cases(real);
    printf("marker: the real rule: %d checks, %d failed\n", checks, fails);
    int bad = fails ? 1 : 0;
    struct { const char *n; place_fn f; } wr[] = {{"no clamp", wrong_noclamp}, {"left and right swapped", wrong_swap}, {"pitch ignored", wrong_nopitch}};
    for (int i = 0; i < 3; i++) {
        checks = fails = 0;
        quiet = 1;
        cases(wr[i].f);
        printf("marker: wrong rule \"%s\": %d of %d checks failed (must be > 0)\n", wr[i].n, fails, checks);
        if (!fails) bad = 1;
    }
    puts(bad ? "marker: FAIL" : "marker: a target in view is marked on itself, any other is pinned to its edge pointing the way; wrong rules are caught");
    return bad;
}
