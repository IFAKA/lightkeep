/*
 * hal_walk.c - a walk through the living world, scored as a walker meets it (ALIVE.md): in the game itself, a
 * walker crosses four lands (plain, wet wood, cold, dry) on a spring morning, 150 s each, walking 8 s then standing
 * 4 s looking round, and counts what reaches its eyes and ears. No real study has an "aliveness" number; these are
 * the measures the research points to (ALIVE.md, section 2):
 *
 *   seen      wild ones come into view (in the lens, nothing solid between, within 40 blocks), a minute
 *   in view   the share of the time a wild one is in view
 *   heard     the calls of living things a minute (birds, crickets, the wild ones' calls, owls)
 *   moving    a wild one in view starting to run (a reaction: from a hunter, from you), a minute
 *   kinds     the living kinds in view over the walk (plants by block and tree form, animals by body plan)
 *   places    how many of the living kinds seen in one land are seen in no other (sameness: none)
 *   dead      the longest stretch with nothing alive seen or heard (s)
 *   events    the trail's wild and life events near the walker (TK_WILD, TK_LIFE), a minute
 *
 * A control walks the same path with the cells' grazers and hunters held at none: the animal measures must fall.
 * usage: build/walk [seed]   (prints a line a land and the whole; exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"
#include "../games/lightkeep/render_int.h"

static int checks, fails;
uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define SEG    (150 * TARGET_FPS)                /* a land's walk */
#define NKIND  256                               /* living kinds: plants 0..127 (block | form), animals 128 + plan */
#define SEE    40.0f

typedef struct { float seen, inview, heard, moving, events, dead; int kinds; uint8_t kind[NKIND]; } score_t;

static uint32_t trail_at(void) { trail_flush(); trail_hdr_t h = {0}; svc_blob_read(TRAIL_BLOB, 0, &h, sizeof h); return h.next; }
static int trail_count(uint32_t from, uint32_t to)
{
    int n = 0;
    for (uint32_t i = from; i < to; i++) {
        trail_ev_t e = {0};
        svc_blob_read(TRAIL_BLOB, sizeof(trail_hdr_t) + (size_t)(i % TRAIL_CAP) * sizeof e, &e, sizeof e);
        n += e.kind == TK_WILD || e.kind == TK_LIFE;
    }
    return n;
}

static bool in_view(const eye_t *e, float x, float y, float z)
{
    float dx = x - e->x, dy = y - e->y, dz = z - e->z, d = sqrtf(dx * dx + dy * dy + dz * dz);
    if (d > SEE || d < 0.5f) return false;
    float a = atan2f(dz, dx) - e->yaw;
    while (a > 3.14159f) a -= 6.28318f;
    while (a < -3.14159f) a += 6.28318f;
    float el = atan2f(dy, sqrtf(dx * dx + dz * dz)) - e->pitch;
    if (fabsf(a) > atanf(e->th) || fabsf(el) > atanf(e->th * RH / RW)) return false;
    return ray_free(e->x, e->y, e->z, dx / d, dy / d, dz / d, d) >= d - 0.6f;
}

static int plant_kind(int b, int x, int z)     /* a living block's kind (0 none) */
{
    if (b == LEAVES || b == LOG) return 1 + (b == LOG) * 8 + tree_form(x, z) * 2 + (tree_stage_at(x, z) >= 3);
    if (b >= FLOWER_R && b <= FLOWER_W) return 20 + (b - FLOWER_R) + 4 * is_mushroom(b, x, z);
    if (b == SAPLING) return 30;
    if (b == GRASS) return 31 + (col_look(x, z) & 15);
    if (b >= CROP0 && b <= CROP2) return 50;
    return 0;
}

static void look_plants(const eye_t *e, score_t *s)   /* a fan of rays over the view: the living blocks they meet */
{
    for (int i = 0; i < 24; i++)
        for (int j = 0; j < 6; j++) {
            float yaw = e->yaw + ((float)i / 23 - 0.5f) * 2 * atanf(e->th), pit = e->pitch + ((float)j / 5 - 0.5f) * 0.6f;
            float dx = cosf(yaw) * cosf(pit), dz = sinf(yaw) * cosf(pit), dy = sinf(pit);
            for (float t = 0.5f; t < SEE; t += 0.4f) {
                int x = ffloor(e->x + dx * t), y = ffloor(e->y + dy * t), z = ffloor(e->z + dz * t);
                if (y < 0 || y >= WH) break;
                int b = get(x, y, z);
                if (b == AIR) continue;
                int k = plant_kind(b, x, z);
                if (k) s->kind[k & 127] = 1;
                break;
            }
        }
}

static void walk_land(int x0, int z0, float dir, score_t *s)
{
    world_load((float)x0 + 0.5f, (float)z0 + 0.5f);
    float px = (float)x0 + 0.5f, pz = (float)z0 + 0.5f, yaw = dir;
    M.tod = (uint32_t)(LK_DAY_LEN * 7 / 24);           /* 7 in the morning */
    ambience_reset();
    int calls0 = mobs_calls;
    uint32_t tr0 = trail_at();
    bool was[MAX_MOBS] = {0}; int gone[MAX_MOBS] = {0}; float lx[MAX_MOBS], lz[MAX_MOBS]; bool ran[MAX_MOBS] = {0};
    int seen = 0, inv = 0, moving = 0, quiet = 0, dead = 0, heard_last = 0;
    for (int f = 0; f < SEG; f++) {
        bool walking = f % (12 * TARGET_FPS) < 8 * TARGET_FPS;
        float look = walking ? 0.4f * sinf((float)f / (3.0f * TARGET_FPS)) : 1.1f * sinf((float)f / (1.3f * TARGET_FPS));
        if (walking) {
            float nx = px + cosf(yaw) * 0.07f, nz = pz + sinf(yaw) * 0.07f;
            int h0 = colh_at(ffloor(px), ffloor(pz)), h1 = colh_at(ffloor(nx), ffloor(nz));
            int top = get(ffloor(nx), h1 - 1, ffloor(nz));
            if (abs(h1 - h0) > 1 || top == WATER || top == LOG || top == LEAVES) yaw += 1.3f + 0.4f * (float)(f % 7);   /* turn from water, a cliff or a trunk */
            else { px = nx; pz = nz; }
        }
        input_t in = {0};
        P.x = px; P.z = pz; P.y = (float)colh_at(ffloor(px), ffloor(pz)); P.vx = P.vy = P.vz = 0; P.hp = 20; P.food = 20;
        P.yaw = yaw + look; P.pitch = -0.08f;
        runner_sim(in);
        eye_t e; view_eye(&e);
        bool any = false;
        for (int i = 0; i < MAX_MOBS; i++) {
            const mob_t *m = &mobs[i];
            bool v = m->type && m->type != MOB_GLOOM && !m->pet && !m->dying && in_view(&e, m->x, m->y + 0.4f, m->z);
            if (v) {
                any = true;
                if (!was[i] && gone[i] > 3 * TARGET_FPS) seen++;
                if (kind_drawn(m->type)) s->kind[128 + kind_plan(m->type, m->home)] = 1;
                float sp = sqrtf((m->x - lx[i]) * (m->x - lx[i]) + (m->z - lz[i]) * (m->z - lz[i]));
                bool r = was[i] && sp > 0.085f;
                if (r && !ran[i]) moving++;
                ran[i] = r;
                gone[i] = 0;
            } else if (++gone[i] > 1000000) gone[i] = 1000000;
            if (!m->type) gone[i] = 1000000;
            was[i] = v; lx[i] = m->x; lz[i] = m->z;
        }
        inv += any;
        int heard = ambience_played(AMB_BIRD) + ambience_played(AMB_CRICKET) + (mobs_calls - calls0);
        if (any || heard != heard_last) quiet = 0; else if (++quiet > dead) dead = quiet;
        heard_last = heard;
        if (f % (2 * TARGET_FPS) == 0) look_plants(&e, s);
    }
    float min = (float)SEG / (60 * TARGET_FPS);
    s->seen = seen / min; s->inview = (float)inv / SEG; s->moving = moving / min;
    s->heard = (ambience_played(AMB_BIRD) + ambience_played(AMB_CRICKET) + (mobs_calls - calls0)) / min;
    s->events = trail_count(tr0, trail_at()) / min; s->dead = (float)dead / TARGET_FPS;
    for (int k = 0; k < NKIND; k++) s->kinds += s->kind[k];
}

static const char *zname[4] = {"plain", "desert", "cold", "wet"};
static int lx_[4], lz_[4];

static void walk_all(score_t *s, score_t *all)
{
    memset(all, 0, sizeof *all);
    for (int z = 0; z < 4; z++) {
        memset(&s[z], 0, sizeof s[z]);
        walk_land(lx_[z], lz_[z], 0.3f + (float)z, &s[z]);
        all->seen += s[z].seen / 4; all->inview += s[z].inview / 4; all->heard += s[z].heard / 4; all->moving += s[z].moving / 4; all->events += s[z].events / 4;
        if (s[z].dead > all->dead) all->dead = s[z].dead;
        for (int k = 0; k < NKIND; k++) all->kind[k] |= s[z].kind[k];
    }
    for (int k = 0; k < NKIND; k++) all->kinds += all->kind[k];
}

static int own_kinds(const score_t *s, int z)          /* kinds seen in land z and no other */
{
    int n = 0;
    for (int k = 0; k < NKIND; k++) {
        if (!s[z].kind[k]) continue;
        bool other = false;
        for (int o = 0; o < 4; o++) other |= o != z && s[o].kind[k];
        n += !other;
    }
    return n;
}

static void print(const char *what, const score_t *s, const score_t *all)
{
    for (int z = 0; z < 4; z++) {
        int an = 0; for (int k = 128; k < NKIND; k++) an += s[z].kind[k];
        printf("  %-7s seen %4.1f/min, in view %3.0f%%, heard %4.1f/min, moving %3.1f/min, events %3.1f/min, dead %4.0f s, kinds %2d (%d animal), own %d\n",
               zname[z], s[z].seen, 100 * s[z].inview, s[z].heard, s[z].moving, s[z].events, s[z].dead, s[z].kinds, an, own_kinds(s, z));
    }
    printf("%s: seen %.1f/min, in view %.0f%%, heard %.1f/min, moving %.1f/min, events %.1f/min, longest dead %.0f s, %d living kinds\n",
           what, all->seen, 100 * all->inview, all->heard, all->moving, all->events, all->dead, all->kinds);
}

int main(int argc, char **argv)
{
    runner_init();
    chosen_seed = argc > 1 ? (uint32_t)atoi(argv[1]) : 4242;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE; S.sound = 4;
    M.start = 1 + SPRING; M.day = 4;
    toast_clear();
    int x0 = ffloor(P.x), z0 = ffloor(P.z), found = 0;
    for (int z = 0; z < 4; z++) lx_[z] = -1;
    for (int r = 0; r < 3000 && found < 4; r += 24)            /* the nearest land of each zone, on dry ground */
        for (int a = 0; a < 32 && found < 4; a++) {
            int x = x0 + (int)(r * cosf(a * 0.19635f)), z = z0 + (int)(r * sinf(a * 0.19635f)), k = climate_zone(x, z);
            if (lx_[k] < 0 && height_at(x, z) > SEA + 1) { lx_[k] = x; lz_[k] = z; found++; }
        }
    CHECK(found == 4, "a land of each zone found (%d)", found);
    if (found < 4) return 1;

    score_t s[4], all, c[4], call;
    walk_all(s, &all);
    print("walk", s, &all);
    wave_hold = 0;
    walk_all(c, &call);
    wave_hold = -1;
    print("control (no grazers, no hunters)", c, &call);
    CHECK(call.seen < all.seen && call.inview < all.inview, "the animal measures fall with the cells empty (%.1f, %.1f)", all.seen, call.seen);

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
