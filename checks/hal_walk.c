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
 * The chorus (ALIVE.md step 2): a minute in each land at dawn, noon, dusk and night in late spring, dry: the birds
 * heard match the place's rate (none lost for want of a perch), dawn far over noon, a lift at dusk, none at night,
 * songs of each land's own; the rate model at a mild spot of each land (a wet wood's dawn near a real one's 42 a
 * minute, a dry land's at most half a plain's); crickets on a warm summer night, none on a cold one.
 * Cave life (LIFE.md 10): a walker creeping up on a den in winter by day sees its signs first, finds its hunter asleep, has it on the trail.
 * usage: build/walk [seed [dir]]   (dir: a picture of each small life the first time it is near) (NOSCRUB=1: the land without its scrub, NOFORMS=1 without the wild plant forms, to compare)   (prints a line a land and the whole; exit status 1 on a failure)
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
#include "lightkeep.h"
#include "render_int.h"

static int checks, fails;
uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define SEG    (150 * TARGET_FPS)                /* a land's walk */
#define NKIND  256                               /* living kinds: plants 0..127 (block | form), animals 128 + plan, birds 200 + song */
#define SEE    40.0f
#define BEAST_PX 6.0f                            /* an animal clearly in view: its body this many pixels long on the 320 screen */

typedef struct { float seen, wild, inview, beast, around, calm, gz, heard, moving, events, dead, birds, crickets, expect, small, flush, sk[SK_N], sign, sg[8], dung, graze, moist; int kinds, songs; uint8_t kind[NKIND]; } score_t;   /* small: share of the time small life is in view; sk: each kind's (SK_ order); sign, sg: signs of life's (SG_ order); dung: piles a square metre of ground round the start, graze, moist: its cells' grazers and moisture */
static int seg = SEG, hour = -1, too_near; static bool hold_hour; static float walk_turn;   /* hold_hour: the clock stands at hour; walk_turn: the walks' heading turned */   /* too_near: frames a sitting bird let the walker within 9.5 blocks */                 /* the walk's length and hour (-1: 7 in the morning) */

static uint32_t trail_at(void) { trail_flush(); trail_hdr_t h = {0}; svc_blob_read(TRAIL_BLOB, 0, &h, sizeof h); return h.next; }
static int dung_sample = 1;                        /* the first walks only: the dung counted round each land */
static const char *shots;                        /* argv[2]: a picture of each kind of small life the first time it is near */
static uint32_t shot_done;                       /* bits: small life kind * 2 + flying, then 8 + a sign's kind * 2 + look */
static uint16_t shot_fb[SCREEN_W * SCREEN_H];
static void shot_file(const char *name)
{
    game_render_full(shot_fb);
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", shots, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = shot_fb[i];
        unsigned char rgb[3] = {(unsigned char)((c >> 11 & 31) * 255 / 31), (unsigned char)((c >> 5 & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}
static void shot(int k, int wing)
{
    if (!shots || shot_done >> (k * 2 + !!wing) & 1) return;
    shot_done |= 1u << (k * 2 + !!wing);
    char name[32];
    snprintf(name, sizeof name, "small%d%s", k, wing ? "fly" : "");
    shot_file(name);
}
static int ground_y(int x, int z);
static void sign_shot(const sign_see_t *o)            /* a sign the first time one of its kind is near: the eye 2.5 blocks from it, turned to it */
{
    int bit = 8 + (o->kind & 7) * 2 + !!o->look;
    if (!shots || shot_done >> bit & 1) return;
    shot_done |= 1u << bit;
    player_t keep = P;
    float a0 = atan2f(o->z - P.z, o->x - P.x), a = a0;
    for (int k = 0; k < 16; k++) {                     /* the first side with a clear sight of it, at its level */
        a = a0 + (float)k * 0.3927f;
        P.x = o->x - 2.5f * cosf(a); P.z = o->z - 2.5f * sinf(a);
        P.y = (float)ground_y(ffloor(P.x), ffloor(P.z));
        float ex = o->x - P.x, ey = o->y + 0.05f - (P.y + 1.6f), ez = o->z - P.z, d = sqrtf(ex * ex + ey * ey + ez * ez);
        if (fabsf(P.y - o->y) < 1.5f && ray_free(P.x, P.y + 1.6f, P.z, ex / d, ey / d, ez / d, d) >= d - 0.3f) break;
    }
    float dx = o->x - P.x, dz = o->z - P.z;
    P.yaw = a; P.pitch = atan2f(o->y - (P.y + 1.6f), sqrtf(dx * dx + dz * dz));
    char name[32];
    snprintf(name, sizeof name, "sign%d%s", o->kind, o->look ? "b" : "");
    shot_file(name);
    P = keep;
}
static int small_trail;                          /* TK_SMALL events met */
static int reacts[6], sign_trail[8];               /* reacts: reactions (mobs.c wary, small.c scold) by RC_*; sign_trail: signs walked by (TK_SIGN), by SG_* */
static int trail_count(uint32_t from, uint32_t to)
{
    int n = 0;
    for (uint32_t i = from; i < to; i++) {
        trail_ev_t e = {0};
        svc_blob_read(TRAIL_BLOB, sizeof(trail_hdr_t) + (size_t)(i % TRAIL_CAP) * sizeof e, &e, sizeof e);
        n += e.kind == TK_WILD || e.kind == TK_LIFE;
        small_trail += e.kind == TK_SMALL;
        if (e.kind == TK_SIGN) sign_trail[e.arg & 7]++;
        if (e.kind == TK_SMALL && (e.arg & 3) == 3 && (e.arg >> 2 & 7) < 6) reacts[e.arg >> 2 & 7]++;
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

static bool in_sight(const eye_t *e, float x, float y, float z)   /* in view for a walker looking round: in the open line of sight, any way */
{
    float dx = x - e->x, dy = y - e->y, dz = z - e->z, d = sqrtf(dx * dx + dy * dy + dz * dz);
    return d <= SEE && d >= 0.5f && ray_free(e->x, e->y, e->z, dx / d, dy / d, dz / d, d) >= d - 0.6f;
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

static int ground_y(int x, int z)              /* the walker's ground: under a tree's crown, not on it */
{
    for (int k = colh_at(x, z) - 1; k > 0; k--) { int b = get(x, k, z); if (b != LEAVES && b != AIR && !(bflag[b] & F_CROSS)) return k + 1; }   /* (in a plant, not on it) */
    return 1;
}

static void walk_land(int x0, int z0, float dir, score_t *s)
{
    world_load((float)x0 + 0.5f, (float)z0 + 0.5f);
    int gsq = 0, gd = 0; float gg = 0, gm = 0;          /* the dung on the ground round the start (signs.c), and what makes it: 25 windows */
    for (int w = 0; w < 25 * dung_sample; w++) {
        int cx = x0 + (w % 5 - 2) * 40, cz = z0 + (w / 5 - 2) * 40;
        world_load((float)cx + 0.5f, (float)cz + 0.5f);
        for (int gz = (cz - 20) / SIGN_G; gz < (cz + 20) / SIGN_G; gz++)
            for (int gx = (cx - 20) / SIGN_G; gx < (cx + 20) / SIGN_G; gx++) {
                int x = gx * SIGN_G, z = gz * SIGN_G;
                if (!in_window(x, z)) continue;
                int t = get(x, colh_at(x, z) - 1, z);
                if (t != GRASS && t != DIRT && t != SAND && t != SNOW && t != GRAVEL) continue;
                sign_see_t o;
                gsq++; gg += (float)eco_count(x, z, EK_GRAZER); gm += (float)climate_at(x, z).m;
                gd += signs_square(gx, gz, &o) && o.kind == SG_DUNG;
            }
    }
    if (dung_sample) world_load((float)x0 + 0.5f, (float)z0 + 0.5f);
    s->dung = gsq ? (float)gd / (float)(gsq * SIGN_G * SIGN_G) : 0; s->graze = gsq ? gg / (float)gsq : 0; s->moist = gsq ? gm / (float)gsq : 0;
    float px = (float)x0 + 0.5f, pz = (float)z0 + 0.5f, yaw = dir;
    M.tod = (uint32_t)(hour >= 0 ? hour : LK_DAY_LEN * 7 / 24);   /* half past noon (dawn at 0, dusk at night_start(): 13 hours) */
    ambience_reset();
    int calls0 = mobs_calls;
    uint32_t tr0 = trail_at();
    bool was[MAX_MOBS] = {0}; int gone[MAX_MOBS] = {0}; float lx[MAX_MOBS], lz[MAX_MOBS]; bool ran[MAX_MOBS] = {0};
    int seen = 0, wild = 0, inv = 0, moving = 0, quiet = 0, dead = 0, heard_last = 0, birds_last = 0, sinv = 0, skv[SK_N] = {0}, fl0 = small_flushes;
    bool swas[SMALL_SEE] = {0}, sflew[SMALL_SEE] = {0};
    int gnv = 0, gkv[8] = {0}, bv = 0, rv = 0, cv = 0;
    for (int f = 0; f < seg; f++) {
        bool walking = f % (12 * TARGET_FPS) < 8 * TARGET_FPS;
        float look = walking ? 0.4f * sinf((float)f / (3.0f * TARGET_FPS)) : 1.1f * sinf((float)f / (1.3f * TARGET_FPS));
        if (walking) {
            float nx = px + cosf(yaw) * 0.07f, nz = pz + sinf(yaw) * 0.07f;
            int h0 = ground_y(ffloor(px), ffloor(pz)), h1 = ground_y(ffloor(nx), ffloor(nz));
            int top = get(ffloor(nx), h1 - 1, ffloor(nz));
            bool bush = get(ffloor(nx), h1, ffloor(nz)) == LEAVES || get(ffloor(nx), h1 + 1, ffloor(nz)) == LEAVES;   /* leaves at the body: a bush, a low crown */
            if (abs(h1 - h0) > 1 || top == WATER || top == LOG || bush) yaw += 1.3f + 0.4f * (float)(f % 7);   /* turn from water, a cliff, a trunk or a bush */
            else { px = nx; pz = nz; }
        }
        input_t in = {0};
        P.x = px; P.z = pz; P.y = (float)ground_y(ffloor(px), ffloor(pz)); P.vx = P.vy = P.vz = 0; P.hp = 20; P.food = 20;
        P.yaw = yaw + look; P.pitch = -0.08f;
        if (hold_hour) M.tod = (uint32_t)hour;
        runner_sim(in);
        eye_t e; view_eye(&e);
        bool any = false, clear = false, round = false, calm = false;
        for (int i = 0; i < MAX_MOBS; i++) {
            const mob_t *m = &mobs[i];
            if (m->type && !m->pet && !m->dying && !round) {   /* round: one clearly seen by a walker looking about */
                float bw = 0.6f, bh, d = sqrtf((m->x - e.x) * (m->x - e.x) + (m->z - e.z) * (m->z - e.z));
                if (kind_drawn(m->type)) kind_size(m->type, m->gene, m->home, &bw, &bh);
                round = bw * (float)(LK_VIEW_W / 2) / (e.th * d) >= BEAST_PX && in_sight(&e, m->x, m->y + 0.4f, m->z);
                calm = round && !m->flee;      /* grazing or looking up, not running */
            }
            bool v = m->type && !m->pet && !m->dying && in_view(&e, m->x, m->y + 0.4f, m->z);
            if (v) {
                any = true;
                if (!was[i] && gone[i] > 3 * TARGET_FPS) { seen++; wild++; }
                if (kind_drawn(m->type)) s->kind[128 + kind_body(m->type, m->gene, m->home)] = 1;
                float bw = 0.6f, bh, d = sqrtf((m->x - e.x) * (m->x - e.x) + (m->z - e.z) * (m->z - e.z));
                if (kind_drawn(m->type)) kind_size(m->type, m->gene, m->home, &bw, &bh);
                clear |= bw * (float)(LK_VIEW_W / 2) / (e.th * d) >= BEAST_PX;   /* big enough on screen to tell what it is */
                float sp = sqrtf((m->x - lx[i]) * (m->x - lx[i]) + (m->z - lz[i]) * (m->z - lz[i]));
                bool r = was[i] && sp > 0.085f;
                if (r && !ran[i]) moving++;
                ran[i] = r;
                gone[i] = 0;
            } else if (++gone[i] > 1000000) gone[i] = 1000000;
            if (!m->type) gone[i] = 1000000;
            was[i] = v; lx[i] = m->x; lz[i] = m->z;
        }
        bool sany = false, sk[SK_N] = {0};
        for (int i = 0; i < SMALL_SEE; i++) {             /* small life (small.c): a bird, butterfly or firefly in view within 24 blocks */
            small_see_t o = {0};
            bool v = small_see(i, &o) && in_view(&e, o.x, o.y, o.z) && (o.x - e.x) * (o.x - e.x) + (o.z - e.z) * (o.z - e.z) < 24 * 24;
            if (v) {
                sany = true; sk[o.kind] = true;
                float d2 = (o.x - e.x) * (o.x - e.x) + (o.z - e.z) * (o.z - e.z);
                if (d2 < (o.kind == SK_FLY ? 9.0f : 100.0f)) shot(o.kind, o.wing);
                if (!swas[i]) seen++;
                s->kind[o.kind == SK_BIRD ? 210 + o.look : 218 + o.kind] = 1;
                bool fl = o.kind == SK_BIRD && o.wing;
                if (o.kind == SK_BIRD && !o.wing && (o.x - P.x) * (o.x - P.x) + (o.y - P.y) * (o.y - P.y) + (o.z - P.z) * (o.z - P.z) < 9.5f * 9.5f) too_near++;
                if (fl && !sflew[i]) moving++;
                sflew[i] = fl;
            }
            swas[i] = v || (swas[i] && o.kind == SK_GLOW);   /* a firefly between flashes is the same one */
        }
        bool gany = false, gk[8] = {0};
        for (int i = 0; i < SIGN_SEE; i++) {              /* signs of life (signs.c): within 13 blocks, as drawn */
            sign_see_t o;
            if (!signs_see(i, &o) || (o.x - e.x) * (o.x - e.x) + (o.z - e.z) * (o.z - e.z) > 13 * 13 || !in_view(&e, o.x, o.y + 0.05f, o.z)) continue;
            gany = true; gk[o.kind & 7] = true;
            if ((o.x - P.x) * (o.x - P.x) + (o.z - P.z) * (o.z - P.z) < 3.5f * 3.5f) sign_shot(&o);
        }
        gnv += gany; for (int k = 0; k < 8; k++) gkv[k] += gk[k];
        any |= sany; sinv += sany;
        for (int k = 1; k < SK_N; k++) skv[k] += sk[k];
        inv += any; bv += clear; rv += round; cv += calm;
        int heard = ambience_played(AMB_BIRD) + ambience_played(AMB_CRICKET) + (mobs_calls - calls0);
        if (any || heard != heard_last) quiet = 0; else if (++quiet > dead) dead = quiet;
        heard_last = heard;
        if (ambience_played(AMB_BIRD) != birds_last) s->kind[200 + ambience_song()] = 1, birds_last = ambience_played(AMB_BIRD);
        if (f % (2 * TARGET_FPS) == 0) look_plants(&e, s);
        if (f % TARGET_FPS == 0 && mood.space == 0) s->expect += chorus_rate(ffloor(px), ffloor(pz));
        if (f % TARGET_FPS == 0) s->gz += (float)wild_grazers(ffloor(px), ffloor(pz)) * TARGET_FPS / (float)seg;   /* the grazers the walk goes through */

    }
    float min = (float)seg / (60 * TARGET_FPS);
    s->seen = seen / min; s->wild = wild / min; s->inview = (float)inv / seg; s->beast = (float)bv / seg; s->around = (float)rv / seg; s->calm = (float)cv / seg; s->moving = moving / min; s->small = (float)sinv / seg; s->flush = (small_flushes - fl0) / min;
    for (int k = 1; k < SK_N; k++) s->sk[k] = (float)skv[k] / seg;
    s->sign = (float)gnv / seg; for (int k = 0; k < 8; k++) s->sg[k] = (float)gkv[k] / seg;
    s->birds = ambience_played(AMB_BIRD) / min; s->expect /= (float)seg / TARGET_FPS; s->crickets = ambience_played(AMB_CRICKET) / min;
    for (int k = 200; k < 200 + NSONG; k++) s->songs += s->kind[k];
    s->heard = (ambience_played(AMB_BIRD) + ambience_played(AMB_CRICKET) + (mobs_calls - calls0)) / min;
    s->events = trail_count(tr0, trail_at()) / min; s->dead = (float)dead / TARGET_FPS;
    for (int k = 0; k < NKIND; k++) s->kinds += s->kind[k];
}

static const char *zname[4] = {"plain", "desert", "cold", "wet"};
static int t_bank(int x, int z)            /* a frog's bank (the rule, written again): its top grass, dirt, sand or gravel, water level or a block under beside it */
{
    static const int dd[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    int h = colh_at(x, z), top = h > 1 ? get(x, h - 1, z) : AIR;
    if (top != GRASS && top != DIRT && top != SAND && top != GRAVEL) return -1;
    for (int k = 0; k < 4; k++) { int wt; if (fish_depth(x + dd[k][0], z + dd[k][1], &wt) && (wt == h - 1 || wt == h - 2)) return k; }
    return -1;
}
static int lx_[4], lz_[4];

static void walk_all(score_t *s, score_t *all)
{
    memset(all, 0, sizeof *all);
    for (int z = 0; z < 4; z++) {
        memset(&s[z], 0, sizeof s[z]);
        walk_land(lx_[z], lz_[z], 0.3f + (float)z + walk_turn, &s[z]);
        all->seen += s[z].seen / 4; all->wild += s[z].wild / 4; all->inview += s[z].inview / 4; all->beast += s[z].beast / 4; all->around += s[z].around / 4; all->sign += s[z].sign / 4; all->heard += s[z].heard / 4; all->moving += s[z].moving / 4; all->events += s[z].events / 4;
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
        int an = 0; for (int k = 128; k < 200; k++) an += s[z].kind[k];
        printf("  %-7s animals %3.0f%% (round %3.0f%%), seen %4.1f/min, in view %3.0f%%, heard %4.1f/min, moving %3.1f/min, events %3.1f/min, dead %4.0f s, kinds %2d (%d animal), own %d; small in view %3.0f%% (birds %.0f%%, butterflies %.0f%%, fireflies %.0f%%), flew up %.1f/min; signs in view %3.0f%% (dung %.0f%%, scat %.0f%%, prints %.0f%%, holes %.0f%%, nests %.0f%%)\n",
               zname[z], 100 * s[z].beast, 100 * s[z].around, s[z].seen, 100 * s[z].inview, s[z].heard, s[z].moving, s[z].events, s[z].dead, s[z].kinds, an, own_kinds(s, z),
               100 * s[z].small, 100 * s[z].sk[SK_BIRD], 100 * s[z].sk[SK_FLY], 100 * s[z].sk[SK_GLOW], s[z].flush,
               100 * s[z].sign, 100 * s[z].sg[SG_DUNG], 100 * s[z].sg[SG_SCAT], 100 * s[z].sg[SG_PRINTS], 100 * s[z].sg[SG_HOLE], 100 * s[z].sg[SG_NEST]);
    }
    printf("%s: animals clearly in view %.0f%% (looking round %.0f%%), seen %.1f/min, in view %.0f%%, heard %.1f/min, moving %.1f/min, events %.1f/min, longest dead %.0f s, %d living kinds\n",
           what, 100 * all->beast, 100 * all->around, all->seen, 100 * all->inview, all->heard, all->moving, all->events, all->dead, all->kinds);
}

/* Herons, dragonflies, striders and crayfish (LIFE.md step 8). Stand points: a lattice round each land's start where water lies within 10 blocks. */
static int stand_pts(int z, int (*pt)[2], int max)
{
    int n = 0, top;
    for (int dx = -48; dx <= 48 && n < max; dx += 6) for (int dz = -48; dz <= 48 && n < max; dz += 6) {
        int x = lx_[z] + dx, zz = lz_[z] + dz, wet = 0;
        for (int a = -8; a <= 8 && !wet; a += 4) for (int b = -8; b <= 8 && !wet; b += 4) wet = fish_depth(x + a, zz + b, &top) > 0;
        if (wet) { pt[n][0] = x; pt[n][1] = zz; n++; }
    }
    return n;
}

static void life8(void)
{
    int L = LK_DAY_LEN, M1 = L / 1440, pts[4][40][2], np[4];
    uint32_t fr = 20000;     /* (small: fsin reduces its angle by a loop) */
    hold_hour = true;
    for (int z = 0; z < 4; z++) { world_load((float)lx_[z] + 0.5f, (float)lz_[z] + 0.5f); np[z] = stand_pts(z, pts[z], 40); }
    /* dragonflies: on a warm sunny calm day over water; none cold, in rain, at night; and over water */
    {
        const char *nm[5] = {"warm sunny day", "cold day", "rain", "night", "warm cloudy day"};
        long came[5] = {0}, seen[5] = {0}, wet = 0, all = 0, arr = 0, arr_wet = 0;
        for (int z = 0; z < 4; z++) for (int p = 0; p < np[z]; p += 4) {
            int px = pts[z][p][0], pz = pts[z][p][1];
            world_load((float)px + 0.5f, (float)pz + 0.5f);
            for (int sc = 0; sc < 4; sc++) {
                small_clear(); climate_hold(sc == 2 ? 200 : 0, 0);
                int d0 = small_darts, dl = small_darts;
                for (int f = 0; f < 90 * TARGET_FPS; f++) {
                    M.day = (uint16_t)(sc == 1 ? 3 * SEASON_D + SEASON_D / 2 : WARMEST); M.tod = (uint32_t)(sc == 3 ? night_start() + 60 * M1 : L * 45 / 100);
                    P.x = (float)px + 0.5f; P.z = (float)pz + 0.5f; P.y = (float)colh_at(px, pz); P.vx = P.vz = 0;
                    small_tick(fr++);
                    if (small_darts > dl) {                    /* the frame one comes: over water already (not hopped there a tick later) */
                        small_see_t a;
                        for (int i = 0; i < SMALL_SEE; i++) if (sc == 0 && small_see(i, &a) && a.kind == SK_DART) { int top; arr++; arr_wet += fish_depth(a.hx, a.hz, &top) > 0; }   /* (its spot) */
                        dl = small_darts;
                    }
                    if (f % 30) continue;
                    small_see_t o;
                    for (int i = 0; i < SMALL_SEE; i++) if (small_see(i, &o) && o.kind == SK_DART) {
                        seen[sc]++;
                        if (sc == 0) { int top; all++; wet += fish_depth((int)floorf(o.x), (int)floorf(o.z), &top) > 0 || o.who < 0; }
                    }
                }
                came[sc] += small_darts - d0;
            }
        }
        climate_hold(0, 0);
        printf("dragonflies came, seen a second: %s %ld/%ld, %s %ld/%ld, %s %ld/%ld, %s %ld/%ld; over water %ld of %ld\n", nm[0], came[0], seen[0], nm[1], came[1], seen[1], nm[2], came[2], seen[2], nm[3], came[3], seen[3], wet, all);
        CHECK(came[0] > 0 && seen[0] > 0, "dragonflies over warm sunny calm water (%ld came)", came[0]);
        CHECK(came[1] == 0 && seen[1] == 0 && came[2] == 0 && seen[2] == 0 && came[3] == 0 && seen[3] == 0, "none when cold, in rain, or at night (%ld %ld %ld)", came[1], came[2], came[3]);
        CHECK(all > 0 && wet * 10 >= all * 8, "dragonflies over water (%ld of %ld)", wet, all);
        CHECK(arr > 0 && arr_wet == arr, "a dragonfly comes over water, not onto land to hop there (%ld of %ld the frame it came)", arr_wet, arr);
    }
    /* herons: the hour, the place, the flush */
    {
        long n[3] = {0}, here[3] = {0}, rate_sum = 0, sp = 0, shal_sum = 0, shal = 0, wrong = 0;
        long hcalls = 0, hflushes = 0;                 /* croaks heard at a flush: exactly one each */
        long flushed[2] = {0}; float fd[2] = {0, 0}, fmin[2] = {99, 99}, fmax[2] = {0, 0};
        long strikes = 0, nb[2] = {0}, nh[2] = {0}, looks = 0, onwater = 0;   /* shallow blocks and heron looks in the low / high take shallows */
        double rs[2] = {0, 0}; double cs[2] = {0, 0};   /* the rule's chances summed */
        for (int z = 0; z < 4; z++) for (int p = 0; p < np[z]; p++) {
            int px = pts[z][p][0], pz = pts[z][p][1], top;
            world_load((float)px + 0.5f, (float)pz + 0.5f);
            M.day = WARMEST - SEASON_D / 4; M.tod = (uint32_t)(night_start() - L / 26);   /* (a cooler day: the bites vary more from place to place) */
            for (int a = -22; a <= 22; a += 3) for (int b = -22; b <= 22; b += 3) {   /* the shallows round (chance) */
                int d = fish_depth(px + a, pz + b, &top);
                if (d == 1 || d == 2) { int r = fish_rate(px + a, pz + b); shal++; shal_sum += r; }
            }
            for (int h = 0; h < 3; h++) {                  /* dawn, noon, deep night */
                int t = h == 0 ? night_start() + 0 * M1 - L / 2 + 0 : 0;
                (void)t;
                small_clear(); climate_hold(0, 0);
                M.day = WARMEST - SEASON_D / 4; M.tod = (uint32_t)(h == 0 ? (int)(night_start() - L / 26) : h == 1 ? L * 40 / 100 : night_start() + L / 5);
                for (int a = -22; a <= 22; a += 3) for (int b = -22; b <= 22; b += 3) {   /* this hour's shallows round, by their take */
                    int d = fish_depth(px + a, pz + b, &top);
                    if (d == 1 || d == 2) { int r = fish_rate(px + a, pz + b); nb[r >= 100]++; rs[r >= 100] += r > 200 ? 200 : r; cs[r >= 100] += small_heron_chance(px + a, pz + b, heron_k()); }
                }
                int h0 = small_herons, st0 = small_strikes, lx = -99999, lz = -99999;
                for (int f = 0; f < 150 * TARGET_FPS; f++) {
                    M.day = WARMEST - SEASON_D / 4; M.tod = (uint32_t)(h == 0 ? (int)(night_start() - L / 26) : h == 1 ? L * 40 / 100 : night_start() + L / 5);
                    P.x = (float)px + 0.5f; P.z = (float)pz + 0.5f; P.y = (float)colh_at(px, pz); P.vx = P.vz = 0;
                    small_tick(fr++);
                    int hx, hz;
                    if (f % 32 == 0 && small_heron(&hx, &hz)) {
                        int d = fish_depth(hx, hz, &top);
                        here[h]++;
                        if (h == 0) { sp++; rate_sum += fish_rate(hx, hz); wrong += d < 1 || d > 2; if (hx != lx || hz != lz) nh[fish_rate(hx, hz) >= 100]++; lx = hx; lz = hz; }   /* (a new heron: counted once) */
                        small_see_t so;   /* where it is drawn: its feet in a water block */
                        for (int k = 0; k < SMALL_N * 3; k++)
                            if (small_see(k, &so) && so.kind == SK_HERON && so.medium == LM_WATER) { looks++; onwater += get(ffloor(so.x), ffloor(so.y), ffloor(so.z)) == WATER; break; }
                    }
                }
                n[h] += small_herons - h0; strikes += small_strikes - st0;
            }
        }
        /* the flush: a heron stood at, then a walker comes on at a walk and at a creep */
        for (int mode = 0; mode < 2; mode++) {
            for (int z = 0; z < 4; z++) for (int p = 0; p < np[z] && flushed[mode] < 12; p++) {
                int px = pts[z][p][0], pz = pts[z][p][1], hx, hz;
                world_load((float)px + 0.5f, (float)pz + 0.5f);
                small_clear(); climate_hold(0, 0);
                int f = 0;
                for (; f < 150 * TARGET_FPS; f++) {
                    M.day = WARMEST; M.tod = (uint32_t)(night_start() - L / 26);
                    P.x = (float)px + 0.5f; P.z = (float)pz + 0.5f; P.y = (float)colh_at(px, pz); P.vx = P.vz = 0;
                    small_tick(fr++);
                    if (small_heron(&hx, &hz)) break;
                }
                if (!small_heron(&hx, &hz)) continue;
                float dx = (float)hx + 0.5f - P.x, dz = (float)hz + 0.5f - P.z, dd = sqrtf(dx * dx + dz * dz);
                if (dd < 16) continue;
                int fl0 = small_hflush[0] + small_hflush[1];
                int hc0 = ambience_played(AMB_HERON);
                float sp_ = mode ? 0.03f : 0.12f, x = P.x, zz = P.z;
                for (int g = 0; g < 600 && small_heron(&hx, &hz); g++) {
                    x += dx / dd * sp_; zz += dz / dd * sp_;
                    M.tod = (uint32_t)(night_start() - L / 26);
                    P.x = x; P.z = zz; P.vx = dx / dd * sp_; P.vz = dz / dd * sp_;
                    small_tick(fr++);
                    float rx = (float)hx + 0.5f - x, rz = (float)hz + 0.5f - zz, r = sqrtf(rx * rx + rz * rz);
                    if (small_hflush[0] + small_hflush[1] > fl0) { hflushes += small_hflush[0] + small_hflush[1] - fl0; hcalls += ambience_played(AMB_HERON) - hc0; flushed[mode]++; fd[mode] += r; fmin[mode] = fminf(fmin[mode], r); fmax[mode] = fmaxf(fmax[mode], r); break; }
                }
            }
        }
        P.vx = P.vz = 0;
        double hr = sp ? (double)rate_sum / sp : 0, sr = shal ? (double)shal_sum / shal : 0;
        printf("herons that came in 150 s at each of the stands: dawn %ld, noon %ld, night %ld (stood there at %ld, %ld, %ld looks); strikes %ld; their spots' bite rate %.0f of 256 vs %.0f for the shallows round (%ld spots); flush at a walk %ld (%.1f blocks, %.1f-%.1f), at a creep %ld (%.1f, %.1f-%.1f)\n",
               n[0], n[1], n[2], here[0], here[1], here[2], strikes, hr, sr, sp, flushed[0], flushed[0] ? fd[0] / flushed[0] : 0, fmin[0], fmax[0], flushed[1], flushed[1] ? fd[1] / flushed[1] : 0, fmin[1], fmax[1]);
        CHECK(hflushes > 0 && hcalls <= hflushes && hcalls * 20 >= hflushes * 19, "a heron flushed gives one croak, never two (%ld croaks heard at %ld flushes; a heron far above you, over 16 blocks off, is out of earshot)", hcalls, hflushes);
        CHECK(n[0] >= 10 && n[0] * 2 >= n[1] * 3 && n[2] * 2 <= n[0], "herons mostly at dawn and dusk (%ld came, %ld by day, %ld by night)", n[0], n[1], n[2]);
        /* the place rule (input matching: a heron's chance in a cell goes with the take there, up to a full one; Gwiazda & Amirowicz 2006
           found herons where the reward was, not where the fish were most): the mean chance of a cell in the good shallows (take 100+) over
           the poor ones is the ratio of their mean take, within 10%, and at least 2x. (The herons that came are too few to show it alone:
           a stand holds one at a time, and the cells that hold are a few.) */
        double ch = nb[1] ? cs[1] / nb[1] : 0, cl = nb[0] ? cs[0] / nb[0] : 0, model = nb[0] && nb[1] && rs[0] > 0 ? (rs[1] / nb[1]) / (rs[0] / nb[0]) : 0, ratio = cl > 0 ? ch / cl : 0;
        printf("heron chance of a cell per slot: %.0f of 65536 in the good shallows (%ld blocks), %.0f in the poor (%ld blocks): %.2fx, the model's mean-take ratio %.2fx; herons that came per 1000 blocks %.1f good, %.1f poor; %ld of %ld looks with the feet in a water block\n",
               ch, nb[1], cl, nb[0], ratio, model, nb[1] ? 1000.0 * nh[1] / nb[1] : 0, nb[0] ? 1000.0 * nh[0] / nb[0] : 0, onwater, looks);
        CHECK(sp > 0 && wrong == 0 && hr >= sr, "herons stand in shallows 1-2 deep of at least the bites of the shallows round (%.0f vs %.0f, %ld outside 1-2 deep)", hr, sr, wrong);
        CHECK(nb[0] >= 100 && nb[1] >= 100 && ratio >= 2 && ratio >= 0.9 * model && ratio <= 1.1 * model, "herons gather where the take is (a cell's chance %.2fx in the good shallows, the model's %.2fx; at least 2x, within 10%%)", ratio, model);
        CHECK(looks > 0 && onwater == looks, "every wading heron stands on a water block (%ld of %ld)", onwater, looks);
        CHECK(strikes > 0, "herons strike (%ld)", strikes);
        CHECK(flushed[0] > 0 && fmax[0] <= 14.6f && fmin[0] >= 11 && flushed[1] > 0 && fmax[1] <= 8.6f && fmin[1] >= 5 && fd[0] / flushed[0] > fd[1] / flushed[1] + 3,
              "a heron flies off at 14 blocks of a walker and 8 of a creeper (%.1f, %.1f)", flushed[0] ? fd[0] / flushed[0] : 0, flushed[1] ? fd[1] / flushed[1] : 0);
    }
    /* striders and crayfish: the field tier, read from what the eye is shown */
    {
        long cells = 0, st[3] = {0}, st_river = 0, cr = 0, cr_bad = 0, cr_river = 0, cr_take = 0, cr_again = 0, water_river = 0, water_n = 0, mud = 0;
        for (int pass = 0; pass < 3; pass++) {             /* 0 a warm day, 1 a cold one, 2 a warm night */
            for (int z = 0; z < 4; z++) for (int p = 0; p < np[z]; p++) {
                int px = pts[z][p][0], pz = pts[z][p][1], top;
                world_load((float)px + 0.5f, (float)pz + 0.5f);
                fish_clear(); climate_hold(0, 0); fr = 20000 + (uint32_t)(p * 97 + z * 31);
                M.day = (uint16_t)(pass == 1 ? 3 * SEASON_D + SEASON_D / 2 : WARMEST); M.tod = (uint32_t)(pass == 2 ? night_start() + 60 * M1 : L * 45 / 100);
                P.x = (float)px + 0.5f; P.z = (float)pz + 0.5f; P.y = (float)colh_at(px, pz); P.vx = P.vz = 0;
                if (pass == 0 && z % 2) for (int a = -20; a <= 20; a++) for (int b = -20; b <= 20; b++) {   /* a muddy bed in the shallows of two of the four lands: no crayfish on it */
                    int d = fish_depth(px + a, pz + b, &top);
                    if (d >= 1 && d <= 2) { set_block(px + a, top - d, pz + b, DIRT); mud++; }
                }
                for (int rep = 0; rep < 4; rep++) {                /* four slots a stand */
                fr += 7200;
                for (int f = 0; f < 24; f++) { M.tod = (uint32_t)(pass == 2 ? night_start() + 60 * M1 : L * 45 / 100); fish_tick(fr++, false); }
                fish_see_t o;
                for (int i = 0; i < FISH_SEE; i++) {
                    if (!fish_see(i, &o)) continue;
                    int x = (int)floorf(o.x), zz = (int)floorf(o.z);
                    if (o.kind == FV_STRIDER) { st[pass]++; st_river += pass == 0 && river_bed(x, zz); }
                    if (o.kind == FV_CRAY && pass == 0) {
                        int d = fish_depth(x, zz, &top), bed = get(x, top - d, zz);
                        cr++; cr_river += river_bed(x, zz) != 0;
                        cr_bad += d < 1 || d > 2 || (bed != STONE && bed != COBBLE && bed != GRAVEL && bed != MOSSY && bed != SAND) || (col_look(x, zz) & 3) == LOOK_LUSH;
                        float sx = P.x, sz = P.z;
                        P.x = (float)x + 1.5f; P.z = (float)zz + 0.5f;   /* (the walker goes to it: a hand's reach is 3 blocks) */
                        bool took = cr_take < 20 && crayfish_take(x, top, zz);
                        if (!took) { P.x = sx; P.z = sz; }
                        if (took) {
                            cr_take++; cr_again += crayfish_take(x, top, zz);
                            for (int f = 0; f < 48; f++) {               /* its square stays bare for the slot */
                                fish_tick(fr++, false);
                                fish_see_t q;
                                for (int k = 0; k < FISH_SEE; k++) if (fish_see(k, &q) && q.kind == FV_CRAY && (int)floorf(q.x) == x && (int)floorf(q.z) == zz) { cr_again++; f = 48; break; }
                            }
                            P.x = sx; P.z = sz; i = FISH_SEE;
                        }
                    }
                }
                }
                if (pass == 0 && p % 3 == 0) for (int a = -8; a <= 8; a += 2) for (int b = -8; b <= 8; b += 2) {
                    int d = fish_depth(px + a, pz + b, &top);
                    if (d >= 1 && d <= 2) { int bed = get(px + a, top - d, pz + b); cells += bed == STONE || bed == COBBLE || bed == GRAVEL || bed == MOSSY || bed == SAND; }
                    if (d) { water_n++; water_river += river_bed(px + a, pz + b) != 0; }
                }
            }
        }
        printf("striders seen: warm day %ld (%ld on a river), cold day %ld, warm night %ld; crayfish on a warm day %ld (%ld cells of stone bed 1-2 deep round; %ld in rivers, water is %.0f%% river), off their stones/depth %ld; taken by hand %ld, again %ld; %ld muddy-bed blocks laid\n",
               st[0], st_river, st[1], st[2], cr, cells, cr_river, water_n ? 100.0 * water_river / water_n : 0, cr_bad, cr_take, cr_again, mud);
        CHECK(st[0] > 0 && st_river == 0, "water striders on still water only (%ld, %ld on a river)", st[0], st_river);
        CHECK(st[1] == 0 && st[2] == 0, "no striders cold or at night (%ld, %ld)", st[1], st[2]);
        CHECK(cr > 0 && cr_bad == 0 && mud > 1000, "crayfish only in clear shallows over stones, none on the mud laid (%ld, %ld wrong, %ld mud blocks)", cr, cr_bad, mud);
        CHECK(cr_river * 100 > cr * (water_n ? 100 * water_river / water_n : 0) , "crayfish are more in streams than the water is (%ld of %ld)", cr_river, cr);
        CHECK(cr_take > 0 && cr_again == 0, "a crayfish is taken by hand once (%ld taken, %ld again)", cr_take, cr_again);
    }
    fish_clear(); small_clear(); climate_hold(-1, -1); hold_hour = false; hour = -1;
}

/* cave life and dens (LIFE.md step 10): a walker creeps up on a den in winter by day, from the side that gets nearest: the signs at its mouth
   (bones, prints, a musk stain) are seen before its hunter is in the world (shown before told), the den is on the trail, the hunter is
   asleep when met, and a walker who creeps does not wake it from 3 blocks. */
static int cave_trail(uint32_t from, uint32_t to, int sub)   /* TK_CAVE events of one kind (arg & 3) */
{
    int n = 0;
    for (uint32_t i = from; i < to; i++) {
        trail_ev_t e = {0};
        svc_blob_read(TRAIL_BLOB, sizeof(trail_hdr_t) + (size_t)(i % TRAIL_CAP) * sizeof e, &e, sizeof e);
        n += e.kind == TK_CAVE && (e.arg & 3) == sub;
    }
    return n;
}
static void cave_walk(void)
{
    int tried = 0, reached = 0, signs_first = 0, hunters = 0, asleep_met = 0, woke_far = 0, up = 0, signs_seen = 0;
    for (int sd = 1; sd <= 40 && tried < 4; sd++) {
        uint32_t seed = ((uint32_t)sd * 2654435761u & 0x3FFFFFFFu) | 1;
        chosen_seed = seed;
        start_world(1, MODE_SURVIVAL); S.nights = NIGHTS_NONE;
        float px = P.x, pz = P.z;
        for (int k = 0; k < 25 && tried < 4; k++) {
            float cx = px + (float)((k % 5) - 2) * 100.0f, cz = pz + (float)(k / 5 - 2) * 100.0f;
            world_load(cx, cz); world_stream_flush();
            P.x = cx + 0.5f; P.z = cz + 0.5f; P.y = (float)colh_at((int)cx, (int)cz);
            input_t in0 = {0}; runner_sim(in0);
            const den_t *dl;
            int nd = dens_list(&dl);
            for (int i = 0; i < nd && tried < 4; i++) {
                den_t d = dl[i];
                int day = 0;
                for (int dd = 1; dd < 400 && !day; dd += 3) { M.day = (uint16_t)dd; if (den_state(&d) == DS_ASLEEP && den_hunter(&d)) day = dd; }
                if (!day) continue;
                tried++;
                int best_d = 1 << 30, best_dir = 0;
                bool ok_seq = false, sg_first = false, got_h = false, was_asleep = false, was_woke = false, trail_den = false, saw_sign = false;
                for (int dir = 0; dir < 8; dir++) {          /* the side the walk gets nearest from */
                    float a = (float)dir * 0.7854f, sx = (float)d.x + 0.5f + 14.0f * cosf(a), sz = (float)d.z + 0.5f + 14.0f * sinf(a);
                    int ix = (int)floorf(sx), iz = (int)floorf(sz);
                    world_load(sx, sz); world_stream_flush();
                    int h = colh_at(ix, iz);
                    if (h > WH - 4 || get(ix, h, iz) != AIR) continue;
                    mobs_clear(); signs_clear(); small_clear(); dens_clear(); toast_clear();
                    M.day = (uint16_t)day; M.tod = LK_DAY_LEN / 3; P.hp = 20;
                    P.x = sx; P.z = sz; P.y = (float)h; P.vx = P.vy = P.vz = 0;
                    uint32_t t0 = trail_at();
                    bool sign_before = false, hunter_in = false, hunter_close = false, asleep = false, woke = false, near3 = false, sign = false;
                    int dmin = 1 << 30;
                    for (int f = 0; f < 35 * TARGET_FPS; f++) {
                        float ex = (float)d.x + 0.5f - P.x, ez = (float)d.z + 0.5f - P.z, dd = sqrtf(ex * ex + ez * ez);
                        P.yaw = atan2f(ez, ex); P.pitch = -0.2f; M.day = (uint16_t)day; M.tod = LK_DAY_LEN / 3; P.hp = 20;
                        input_t in = {0};
                        if (dd > 1.0f) in.ly = 127;
                        in.held = BTN_SNEAK;
                        runner_sim(in);   /* (nobody looks at these frames: the update alone) */
                        sign_see_t o;
                        for (int q = 0; q < SIGN_SEE; q++)
                            if (signs_see(q, &o) && (o.kind == SG_BONES || o.kind == SG_MUSK || o.kind == SG_PRINTS)) {
                                float sx2 = o.x - ((float)d.x + 0.5f), sz2 = o.z - ((float)d.z + 0.5f);
                                if (sx2 * sx2 + sz2 * sz2 < 9 * 9) { sign = true; if (!hunter_close) sign_before = true; }
                            }
                        for (int q = 0; q < MAX_MOBS; q++)
                            if (mobs[q].type == MOB_FOX && (mobs[q].pad0 & 8)) {
                                if (!hunter_in) { hunter_in = true; asleep = mobs[q].pad0 & 4; }
                                float mx = mobs[q].x - P.x, mz = mobs[q].z - P.z;
                                if (mx * mx + mz * mz < 36) hunter_close = true;
                                if (mx * mx + mz * mz < 9) { near3 = true; woke |= (mobs[q].pad0 & 32) != 0 || !(mobs[q].pad0 & 4); }
                            }
                        int di = (int)(dd * 10);
                        if (di < dmin) dmin = di;
                        if (dd < 2.5f) break;
                    }
                    uint32_t t1 = trail_at();
                    if (dmin < best_d) {
                        best_d = dmin; best_dir = dir;
                        ok_seq = dmin < 40; sg_first = sign_before; got_h = hunter_in; was_asleep = asleep; was_woke = near3 && woke;
                        trail_den = cave_trail(t0, t1, 0) > 0; saw_sign = sign;
                    }
                    if (ok_seq) break;                       /* (a side that got there is enough) */
                }
                (void)best_dir;
                reached += ok_seq; signs_first += ok_seq && sg_first; hunters += ok_seq && got_h; asleep_met += ok_seq && got_h && was_asleep;
                woke_far += ok_seq && was_woke; up += ok_seq && trail_den; signs_seen += ok_seq && saw_sign;
            }
        }
    }
    printf("cave walk: %d dens tried, creeping up to 4 blocks reached %d; signs seen first %d, signs seen %d, hunter in the world %d (asleep %d, awake within 3 blocks %d), den on the trail %d\n",
           tried, reached, signs_first, signs_seen, hunters, asleep_met, woke_far, up);
    CHECK(tried >= 2 && reached >= 2, "dens found and walked up to (%d tried, %d reached)", tried, reached);
    CHECK(signs_seen == reached && signs_first == reached, "a den's signs are seen on the way in, before its hunter is within 6 blocks (%d of %d, first %d)", signs_seen, reached, signs_first);
    CHECK(hunters > 0 && asleep_met == hunters, "a winter den's hunter is asleep when first in the world (%d of %d)", asleep_met, hunters);
    CHECK(up == reached, "each den walked up to is on the trail (%d of %d)", up, reached);
}

int main(int argc, char **argv)
{
    spawn_plain_only = true;                               /* this check pins a seed's old start: the plain one, with no tree asked (PLAN 19.8 step 9) */
    runner_init(); if (getenv("NOSCRUB")) scrub_grows = false; if (getenv("NOFORMS")) forms_grow = false;
    chosen_seed = argc > 1 ? (uint32_t)atoi(argv[1]) : 4242;
    shots = argc > 2 ? argv[2] : NULL;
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
    dung_sample = 0;
    if (shots) {                                         /* a fox's kill, for the picture: none fell on the walks */
        world_load((float)lx_[0] + 0.5f, (float)lz_[0] + 0.5f);
        P.x = (float)lx_[0] + 0.5f; P.z = (float)lz_[0] + 0.5f; P.y = (float)ground_y(lx_[0], lz_[0]);
        signs_kill(P.x + 3, P.z, false);
        input_t in = {0}; runner_sim(in);
        sign_see_t o;
        if (signs_see(SIGN_GRID, &o)) sign_shot(&o);
        signs_clear();
    }
    print("walk", s, &all);
    wave_hold = 0;
    walk_all(c, &call);
    wave_hold = -1;
    print("control (no grazers, no hunters)", c, &call);
    CHECK(call.wild < all.wild && call.around < all.around, "the animal measures fall with the cells empty (wild ones seen %.1f, %.1f a minute; in sight %.0f%%, %.0f%%)", all.wild, call.wild, 100 * all.around, 100 * call.around);   /* (seen counts the birds too) */

    /* the chorus by the hour (ALIVE.md step 2): a minute in each land at dawn, noon, dusk and night, late spring, dry */
    static const char *hname[4] = {"dawn", "noon", "dusk", "night"};
    int L = LK_DAY_LEN, hours[4] = {L / 40, L * 35 / 100, night_start() - L / 24, night_start() + L / 10};
    score_t h[4][4], hall;
    seg = 60 * TARGET_FPS;
    M.day = SEASON_D * 3 / 4; climate_hold(0, 0);           /* late spring (the breeding season), dry: the chorus at its fullest */
    for (int i = 0; i < 4; i++) {
        hour = hours[i];
        walk_all(h[i], &hall);
        printf("%-5s", hname[i]);
        for (int z = 0; z < 4; z++) printf("  %s birds %4.1f of %.1f (%d songs) crickets %3.1f animals %.0f%% round %.0f%%", zname[z], h[i][z].birds, h[i][z].expect, h[i][z].songs, h[i][z].crickets, 100 * h[i][z].beast, 100 * h[i][z].around);
        printf("\n");
    }
    hour = -1; seg = SEG;
    float dawn = 0, noon = 0, dusk = 0, sung = 0, meant = 0;
    for (int z = 0; z < 4; z++) dawn += h[0][z].birds, noon += h[1][z].birds, dusk += h[2][z].birds;
    for (int i = 0; i < 3; i++) for (int z = 0; z < 4; z++) sung += h[i][z].birds, meant += h[i][z].expect;
    CHECK(sung >= 0.7f * meant && sung <= 1.3f * meant, "the birds sing as often as the place holds them (%.0f of %.0f a minute): none lost for want of a perch", sung, meant);
    CHECK(dawn >= 2.5f * noon, "a dawn chorus: dawn's birds at least 2.5 times noon's (%.1f, %.1f)", dawn, noon);
    CHECK(dusk > noon, "a lift at dusk (%.1f, noon %.1f)", dusk, noon);
    /* the rate model at each land's middle: a warm wet wood's dawn near a real one (about 42 a minute), a dry land's
       a third of a plain's, a frozen dawn quieter */
    int zr[4];
    for (int z = 0; z < 4; z++) {
        M.tod = (uint32_t)hours[0];
        int wx = lx_[z], wz = lz_[z];
        for (int r = 0; r < 400 && climate_temp_now(wx, wz) < T_FREEZE + 10 * DEG; r += 16) wx = lx_[z] + r, wz = lz_[z] - r / 2;   /* a mild spot of that land */
        for (int r = 0; r < 400 && climate_zone(wx, wz) != z; r += 8) wx += 8;
        zr[z] = chorus_rate(wx, wz);
    }
    printf("chorus rate at dawn, a mild spot: plain %d, desert %d, cold %d, wet %d a minute\n", zr[0], zr[1], zr[2], zr[3]);
    CHECK(zr[Z_WET] >= 20 && zr[Z_WET] <= 45, "a wet wood's dawn: 20-45 songs a minute (real dawns about 42; %d)", zr[Z_WET]);
    CHECK(zr[Z_DESERT] * 2 <= zr[Z_PLAIN], "a dry land's dawn at most half a plain's (%d, %d)", zr[Z_DESERT], zr[Z_PLAIN]);
    float night_birds = 0; for (int z = 0; z < 4; z++) night_birds += h[3][z].birds;
    CHECK(night_birds == 0, "no songbird at night (%.1f)", night_birds);
    for (int z = 0; z < 4; z++) CHECK(h[0][z].songs >= 2 || z == 2, "%s: at least 2 birds' songs at dawn (%d)", zname[z], h[0][z].songs);
    /* not one set everywhere: the lands' dawn sets differ (counting songs heard in one land only was luck: the walks
       cross into a neighbour's land, and a dry land that missed its own lark made the lark the plain's own) */
    int sets = 0;
    for (int z = 0; z < 4; z++) {
        bool same = false;
        for (int y = 0; y < z && !same; y++) same = !memcmp(&h[0][z].kind[200], &h[0][y].kind[200], NSONG);
        sets += !same;
    }
    CHECK(sets >= 3, "the lands sound different at dawn: at least 3 different sets of songs in 4 lands (%d)", sets);

    /* small life (ALIVE.md step 3): birds sitting let no walker nearer than 10 blocks; the summer adds butterflies by
       day and fireflies at dusk where it is warm; a winter dusk has none */
    CHECK(too_near == 0, "a sitting bird lets you no nearer than 10 blocks (%d frames nearer)", too_near);
    CHECK(s[Z_PLAIN].small >= 0.10f, "small life in view on a spring morning's plain at least a tenth of the time (%.0f%%; the animals alone were 6%%)", 100 * s[Z_PLAIN].small);
    CHECK(s[Z_PLAIN].sk[SK_BIRD] > s[Z_COLD].sk[SK_BIRD], "more birds seen where the place holds more (plain %.0f%%, cold %.0f%%)", 100 * s[Z_PLAIN].sk[SK_BIRD], 100 * s[Z_COLD].sk[SK_BIRD]);
    float fl = 0; for (int z = 0; z < 4; z++) fl += s[z].flush;
    CHECK(fl > 0 && small_trail > 0, "birds fly up as the walker comes, each on the trail (%.1f a minute, %d trail events)", fl / 4, small_trail);
    score_t su[4], sall, ev[4], eall, wi[4], wall0;
    M.day = SEASON_D + SEASON_D / 2; hour = L * 30 / 100;  /* a dry midsummer's late morning */
    walk_all(su, &sall);
    print("summer day", su, &sall);
    hour = night_start() + L / 24;                          /* its evening */
    walk_all(ev, &eall);
    print("summer evening", ev, &eall);
    M.day = SEASON_D * 3 + SEASON_D / 2;                    /* a midwinter evening */
    hour = night_start() + L / 24;
    walk_all(wi, &wall0);
    print("winter evening", wi, &wall0);
    float fly = 0, glow = 0, glow_w = 0, sm0 = 0, sm1 = 0;
    for (int z = 0; z < 4; z++) fly += su[z].sk[SK_FLY] / 4, glow += ev[z].sk[SK_GLOW] / 4, glow_w += wi[z].sk[SK_GLOW], sm0 += s[z].small / 4, sm1 += su[z].small / 4;
    printf("small life in view: a spring morning %.1f%%, a summer day %.1f%% (butterflies %.1f%%)\n", 100 * sm0, 100 * sm1, 100 * fly);
    CHECK(fly >= 0.05f, "butterflies on a warm summer day (%.0f%% of the time in view)", 100 * fly);
    CHECK(sm1 >= 0.15f && sm1 > sm0, "small life in view on a summer day at least 15%% of the time, more than a spring morning (%.0f%%, %.0f%%)", 100 * sm1, 100 * sm0);
    CHECK(glow >= 0.03f, "fireflies on a summer evening (%.0f%% of the time in view)", 100 * glow);
    CHECK(glow_w == 0, "none on a winter evening (%.0f%%)", 100 * glow_w);
    float newk = 0, frog_w = 0;                             /* LIFE.md step 3: the four new slots are theirs, and none come yet (steps 7-9) */
    for (int z = 0; z < 4; z++) for (int k = SK_FROG + 1; k < SK_N; k++) if (k != SK_BAT && k != SK_MOTH && k != SK_DART && k != SK_HERON && k != SK_OTTER) newk += s[z].sk[k] + su[z].sk[k] + ev[z].sk[k] + wi[z].sk[k];
    for (int z = 0; z < 4; z++) frog_w += wi[z].sk[SK_FROG];
    printf("frogs in view on the walks: a spring morning %.1f%%, a summer day %.1f%%, a summer evening %.1f%%, a winter evening %.1f%%\n",
           25 * (s[0].sk[SK_FROG] + s[1].sk[SK_FROG] + s[2].sk[SK_FROG] + s[3].sk[SK_FROG]), 25 * (su[0].sk[SK_FROG] + su[1].sk[SK_FROG] + su[2].sk[SK_FROG] + su[3].sk[SK_FROG]),
           25 * (ev[0].sk[SK_FROG] + ev[1].sk[SK_FROG] + ev[2].sk[SK_FROG] + ev[3].sk[SK_FROG]), 25 * frog_w);
    CHECK(newk == 0, "no dragonfly, heron or mouse comes before its own step (%.1f%%)", 100 * newk);
    CHECK(frog_w == 0, "no frog on a winter walk (%.1f%%)", 100 * frog_w);
    hour = -1;

    /* crickets: a warm summer night has them, chirping faster the warmer (Dolbear); a night under 13 C none */
    M.day = SEASON_D + SEASON_D / 2; M.tod = (uint32_t)(night_start() + L / 10);
    int wx = 0, wz = 0, wt = -999;
    for (int d = 0; d < 40000 && wt < T_FREEZE + 16 * DEG; d += 400)
        for (int sgn = -1; sgn <= 1; sgn += 2) {
            int z = lz_[0] + sgn * d, t = climate_temp_now(lx_[0], z);
            if (t > wt && height_at(lx_[0], z) > SEA + 1) wt = t, wx = lx_[0], wz = z;
        }
    lx_[0] = wx; lz_[0] = wz; hour = (int)M.tod;
    score_t warm[4], wall;
    walk_all(warm, &wall);
    printf("a summer night at %.1f C: crickets %.1f a minute; the first land's night above: %.1f\n", (wt - T_FREEZE) / (float)DEG, warm[0].crickets, h[3][0].crickets);
    CHECK(wt >= T_FREEZE + 16 * DEG && warm[0].crickets >= 2, "a warm night has crickets (%.1f C, %.1f a minute)", (wt - T_FREEZE) / (float)DEG, warm[0].crickets);
    CHECK(h[3][2].crickets == 0, "a cold night has none (%.1f)", h[3][2].crickets);

    printf("reactions on the walks' trail: a grazer looked up at you %d, ran from you %d, ran as another ran %d, looked up at birds flying %d, heard a scold %d; birds scolded a fox %d\n",
           reacts[RC_LOOK], reacts[RC_YOU], reacts[RC_SPREAD], reacts[RC_BIRDS], reacts[RC_CALL], reacts[RC_SCOLD]);
    /* reactions (ALIVE.md step 4; bands in build/hunt): the grazers met run from the walker, one running starts others,
       and the birds' flight makes them look up */
    CHECK(reacts[RC_YOU] > 0 && reacts[RC_LOOK] >= reacts[RC_YOU] / 2, "grazers look up and run as you come (%d, %d)", reacts[RC_LOOK], reacts[RC_YOU]);
    CHECK(reacts[RC_SPREAD] > 0 && reacts[RC_BIRDS] > 0, "one running starts others, birds flying make them look up (%d, %d)", reacts[RC_SPREAD], reacts[RC_BIRDS]);

    /* signs of life (ALIVE.md step 5): a walker meets more of what lived than of the living; dung as the deer's
       (13-34 piles a day each, lasting weeks wet and months dry: about one a 50 square metres where deer are usual) */
    printf("signs: walked by %d dung, %d scat, %d prints, %d holes, %d nests, %d kills; dung a square metre: ", sign_trail[SG_DUNG], sign_trail[SG_SCAT], sign_trail[SG_PRINTS], sign_trail[SG_HOLE], sign_trail[SG_NEST], sign_trail[SG_KILL]);
    for (int z = 0; z < 4; z++) printf("%s 1 in %.0f (grazers %.0f, moisture %.0f)%s", zname[z], s[z].dung > 0 ? 1 / s[z].dung : 0.0f, s[z].graze, s[z].moist, z < 3 ? ", " : "\n");
    CHECK(all.sign >= 2 * all.inview, "signs of life in view at least twice as often as the animals (%.0f%%, %.0f%%)", 100 * all.sign, 100 * all.inview);
    int dry = 0, wetl = 0, sgt = 0;
    for (int z = 1; z < 4; z++) { if (s[z].moist < s[dry].moist) dry = z; if (s[z].moist > s[wetl].moist) wetl = z; }
    for (int k = 1; k < 8; k++) sgt += sign_trail[k];
    float u = s[Z_PLAIN].dung * 128 / fmaxf(s[Z_PLAIN].graze, 1) * 256 / fmaxf(384 - s[Z_PLAIN].moist, 1);   /* the plain's, per usual grazers and lasting */
    CHECK(u >= 1 / 80.0f && u <= 1 / 30.0f, "dung where the grazers and the lasting are usual: one in 30-80 square metres (1 in %.0f)", 1 / fmaxf(u, 1e-6f));
    CHECK(s[dry].dung / fmaxf(s[dry].graze, 1) > s[wetl].dung / fmaxf(s[wetl].graze, 1), "dung lasts longer in the dry: more a grazer in the %s than the %s", zname[dry], zname[wetl]);
    CHECK(wi[Z_COLD].sg[SG_PRINTS] > 0, "prints in the snow of a winter evening's cold land (%.0f%% of the time in view)", 100 * wi[Z_COLD].sg[SG_PRINTS]);
    CHECK(sgt > 0, "signs walked by are on the trail (%d)", sgt);
    /* grazers by the hour (ALIVE.md step 9): with the clock held, three walks of two minutes in each land at dawn and at
       midday, late spring, dry; then a winter's dawn. A walker looking round (in the open line of sight, any way, big
       enough to tell) against the model P = 1 - exp(-lambda), lambda = groups a seen area x the share out: an open
       grassland about 50% at dawn and dusk, 13% at midday; a cold or wet land 3-10% (roe, hare and rabbit densities,
       group sizes and sighting distances: ALIVE.md step 9); winter's lambda 0.6-0.8 of spring's */
    M.day = SEASON_D * 3 / 4; climate_hold(0, 0);
    {
        float gr[3][4] = {{0}}, gg[3][4] = {{0}}, gc[3] = {0}, ga[3] = {0}; score_t g4[4], gall;
        int ghour[2] = {L / 30, L * 35 / 100};
        seg = 120 * TARGET_FPS; hold_hour = true;
        for (int i = 0; i < 3; i++)
            for (int t = 0; t < 3; t++) {
                if (i == 2) M.day = 3 * SEASON_D + SEASON_D / 2;   /* midwinter */
                hour = ghour[i == 2 ? 0 : i]; walk_turn = 2.1f * (float)t;
                walk_all(g4, &gall);
                for (int z = 0; z < 4; z++) gr[i][z] += g4[z].around / 3, gg[i][z] += g4[z].gz / 3, gc[i] += g4[z].calm / 12, ga[i] += g4[z].around / 12;
            }
        hold_hour = false; walk_turn = 0; seg = SEG; hour = -1; M.day = SEASON_D * 3 / 4;
        /* lambda by the model at the grazers walked through (128: the usual): an open grassland's dawn 0.69 (P 50%),
           midday 0.14 (P 13%), winter's dawn 0.7 of spring's; seen: lambda = -ln(1 - P), pooled over the lands */
        static const char *gname[3] = {"spring dawn", "spring midday", "winter dawn"};
        static const float lam0[3] = {0.69f, 0.14f, 0.69f * 0.7f};
        float seen[3] = {0}, meant[3] = {0};
        for (int i = 0; i < 3; i++) {
            for (int z = 0; z < 4; z++) seen[i] += -logf(1 - fminf(gr[i][z], 0.95f)), meant[i] += lam0[i] * gg[i][z] / 128;
            printf("grazers in sight looking round, %-13s plain %3.0f%% (%3.0f), desert %3.0f%% (%3.0f), cold %3.0f%% (%3.0f), wet %3.0f%% (%3.0f); lambda %.2f, the model's %.2f\n", gname[i],
                   100 * gr[i][0], gg[i][0], 100 * gr[i][1], gg[i][1], 100 * gr[i][2], gg[i][2], 100 * gr[i][3], gg[i][3], seen[i], meant[i]);
        }
        for (int i = 0; i < 3; i++) CHECK(seen[i] >= 0.5f * meant[i] && seen[i] <= 2 * meant[i], "%s: grazers in sight as the model has them at the grazers there, within a factor of 2 (lambda %.2f, %.2f)", gname[i], seen[i], meant[i]);
        /* watched before they run: they run only inside 6-8 blocks (real roe 42-65 m, hares 70 m: de Boer 2004, Mayer 2025,
           at the game's 7 m a block) and look up from twice that, so of the area they are seen in (to 26 blocks) a tenth is
           inside their flight ring: most of the time in sight they graze or look up */
        float calm = gc[0] / fmaxf(ga[0], 1e-6f);
        CHECK(calm >= 0.7f, "watched before they run: grazers in sight at dawn are calm (grazing, looking up) at least 70%% of the time (%.0f%%)", 100 * calm);
        CHECK(seen[0] >= 2.5f * seen[1], "out at dawn, resting by day: dawn's lambda at least 2.5 times midday's (%.2f, %.2f)", seen[0], seen[1]);
    }
    /* fish seen in the water (LIFE.md step 4; bands in build/fish): a walker along a shore of shallow water, at a walk
       (fast enough to scatter what it comes near), looking at the water: the share of the time a fish or a school is in
       view, by a summer day and at night (none) */
    {
        float fday = 0, fnight = 0; int shores = 0;
        M.day = SEASON_D + SEASON_D / 2; climate_hold(0, 0); hold_hour = true;
        for (int z = 0; z < 4; z++) {
            int sx = 0, sz = 0, wd = 0; bool found = false; float wdir = 0;   /* a shore by 1-2 deep water near the land's start */
            for (int r = 0; r < 300 && !found; r += 3)
                for (int a = 0; a < 16 && !found; a++) {
                    int x = lx_[z] + (int)((float)r * cosf((float)a * 0.3927f)), zz = lz_[z] + (int)((float)r * sinf((float)a * 0.3927f));
                    if (height_at(x, zz) < SEA + 1 || height_at(x, zz) > SEA + 2) continue;
                    for (int k = 0; k < 4 && !found; k++) {
                        int wx = x + (k == 0) - (k == 1), wz = zz + (k == 2) - (k == 3);
                        if (height_at(wx, wz) > SEA - 3 && height_at(wx, wz) < SEA) {
                            world_load((float)x + 0.5f, (float)zz + 0.5f);
                            int top; wd = fish_depth(wx, wz, &top);
                            if (wd >= 1 && wd <= 2) found = true, sx = x, sz = zz, wdir = atan2f((float)(wz - zz), (float)(wx - x));
                        }
                    }
                }
            if (!found) { printf("fish seen: no shallow shore near the %s land's start\n", zname[z]); continue; }
            shores++;
            for (int night = 0; night < 2; night++) {
                hour = night ? night_start() + L / 12 : L * 30 / 100;
                float px = (float)sx + 0.5f, pz = (float)sz + 0.5f, yaw = wdir + 1.5708f;   /* the water on the left */
                int in = 0, n = 60 * TARGET_FPS;   /* a minute */
                for (int f = 0; f < n; f++) {
                    float nx = px + cosf(yaw) * 0.14f, nz = pz + sinf(yaw) * 0.14f;
                    int h0 = ground_y(ffloor(px), ffloor(pz)), h1 = ground_y(ffloor(nx), ffloor(nz));
                    int top = get(ffloor(nx), h1 - 1, ffloor(nz)), d;
                    float wx = px + cosf(yaw - 1.5708f) * 1.5f, wz = pz + sinf(yaw - 1.5708f) * 1.5f;
                    if (abs(h1 - h0) > 1 || top == WATER || top == LOG || !in_window(ffloor(nx), ffloor(nz))) yaw += 0.35f;   /* the water or a step ahead */
                    else {
                        px = nx; pz = nz;
                        if (!fish_depth(ffloor(wx), ffloor(wz), &d)) yaw -= 0.12f;   /* lost the water on the left: back to it */
                    }
                    input_t ip = {0};
                    P.x = px; P.z = pz; P.y = (float)ground_y(ffloor(px), ffloor(pz)); P.vx = P.vy = P.vz = 0; P.hp = 20; P.food = 20;
                    P.yaw = yaw - 0.7f + 0.3f * sinf((float)f / (2.0f * TARGET_FPS)); P.pitch = -0.35f;   /* looking at the water */
                    M.tod = (uint32_t)hour;
                    runner_sim(ip);
                    eye_t e; view_eye(&e);
                    bool any = false; fish_see_t o;
                    for (int i = FISH_RINGS + 2; i < FISH_SEE && !any; i++)
                        any = fish_see(i, &o) && (o.kind == FV_SWIM || o.kind == FV_SCHOOL) && in_view(&e, o.x, o.y, o.z);
                    in += any && f >= 16;   /* the first 16 frames: what showed before the clock jumped (a look every 8) */
                }
                float sh = (float)in / (float)(n - 16);
                printf("fish seen by a walker along the %s land's shore (water %d deep) %s: %.0f%% of the time\n", zname[z], wd, night ? "at night" : "on a summer day", 100 * sh);
                if (night) fnight += sh; else fday += sh;
            }
        }
        hold_hour = false; hour = -1;
        CHECK(shores >= 2, "shallow shores found to walk (%d of 4 lands)", shores);
        CHECK(shores && fday / (float)shores >= 0.10f, "a walker by clear shallow water sees fish at least a tenth of a summer day's walk (%.0f%%)", shores ? 100 * fday / (float)shores : 0);
        CHECK(fnight == 0, "none at night (%.0f%%)", 100 * fnight);
    }
    /* worms (LIFE.md step 5): in each land's start, the squares round the player counted over 8 days' slots in each
       weather and hour: worms only on wet ground (rain, or soaked after it), none dry or in snow, more at night than by
       day, more on rich soil, none by a torch; a press on one picks it up; a spade of rich wet soil turns one up far
       more often than poor dry soil's; by day in rain thrushes and crows sit on the worm ground */
    {
        enum { W_DRY, W_RAIN_N, W_RAIN_D, W_SOAK_N, W_SNOW, NW };
        static const char *wn[NW] = {"dry", "rain at night", "rain by day", "soaked at night", "snow"};
        long cnt[NW] = {0}, sqs[NW] = {0}, rich[2] = {0}, rich_sq[2] = {0};
        int L = LK_DAY_LEN, day0 = SEASON_D + SEASON_D / 2;
        hold_hour = true;
        input_t in0 = {0};
        for (int z = 0; z < 4; z++) {
            world_load((float)lx_[z] + 0.5f, (float)lz_[z] + 0.5f);
            for (int w = 0; w < NW; w++) {
                climate_hold(w == W_DRY ? 0 : w == W_SOAK_N ? 0 : 200, w == W_SNOW);
                soil_hold = w == W_DRY ? -SOIL_MAX : SOIL_MAX;
                for (int k = 0; k < 8; k++) {
                    M.day = (uint16_t)(day0 + k); M.tod = (uint32_t)(w == W_RAIN_D ? L * 35 / 100 : night_start() + L / 10);
                    P.x = (float)lx_[z] + 0.5f; P.z = (float)lz_[z] + 0.5f; P.y = (float)ground_y(lx_[z], lz_[z]); P.vx = P.vy = P.vz = 0; P.hp = 20; P.food = 20;
                    signs_clear(); runner_sim(in0);
                    M.day = (uint16_t)(day0 + k); M.tod = (uint32_t)(w == W_RAIN_D ? L * 35 / 100 : night_start() + L / 10);
                    int gx0 = ffloor(P.x / SIGN_G), gz0 = ffloor(P.z / SIGN_G);
                    for (int dz = -10; dz <= 10; dz++) for (int dx = -10; dx <= 10; dx++) {
                        sign_see_t o;
                        int x = (gx0 + dx) * SIGN_G, zz = (gz0 + dz) * SIGN_G, top = get(x, colh_at(x, zz) - 1, zz);
                        if (!in_window(x, zz) || (top != GRASS && top != DIRT)) continue;
                        bool got = worms_square(gx0 + dx, gz0 + dz, &o);
                        cnt[w] += got; sqs[w]++;
                        if (w == W_RAIN_N) {
                            int s = worms_soil(x, zz), r = s >= 140 ? 1 : s <= 100 ? 0 : -1;
                            if (r >= 0) { rich[r] += got; rich_sq[r]++; }
                        }
                    }
                }
            }
        }
        float sh[NW];
        for (int w = 0; w < NW; w++) { sh[w] = sqs[w] ? (float)cnt[w] / (float)sqs[w] : 0; printf("worms %s: %ld of %ld grass squares (%.1f%%)\n", wn[w], cnt[w], sqs[w], 100 * sh[w]); }
        float rr = rich_sq[1] && rich_sq[0] && rich[0] ? ((float)rich[1] / (float)rich_sq[1]) / ((float)rich[0] / (float)rich_sq[0]) : 0;
        printf("worms in rain at night on rich soil / poor: %.2f (%ld of %ld, %ld of %ld)\n", rr, rich[1], rich_sq[1], rich[0], rich_sq[0]);
        CHECK(cnt[W_DRY] == 0 && cnt[W_SNOW] == 0, "no worms on dry ground or in snow (%ld, %ld)", cnt[W_DRY], cnt[W_SNOW]);
        CHECK(sh[W_RAIN_N] >= 0.05f && sh[W_RAIN_N] <= 0.30f, "rain at night: worms on 5-30%% of grass squares (%.1f%%)", 100 * sh[W_RAIN_N]);
        CHECK(sh[W_SOAK_N] > 0 && sh[W_SOAK_N] < sh[W_RAIN_N], "soaked ground after rain: fewer than in rain, not none (%.1f%%, %.1f%%)", 100 * sh[W_SOAK_N], 100 * sh[W_RAIN_N]);
        CHECK(sh[W_RAIN_N] >= 1.8f * sh[W_RAIN_D] && sh[W_RAIN_D] > 0, "more at night: rain at night at least 1.8 times rain by day (%.1f%%, %.1f%%)", 100 * sh[W_RAIN_N], 100 * sh[W_RAIN_D]);
        CHECK(rr >= 1.4f, "more on rich soil: rich / poor at least 1.4 (%.2f)", rr);

        /* a torch: none within 3 blocks of it; a press on a worm picks it up (rain at night, the wet land) */
        world_load((float)lx_[3] + 0.5f, (float)lz_[3] + 0.5f);
        climate_hold(200, 0); soil_hold = SOIL_MAX;
        int before = 0, after = 0, tx = -1, ty = 0, tz = 0;
        for (int pass = 0; pass < 2; pass++)
            for (int k = 0; k < 40; k++) {
                M.day = (uint16_t)(day0 + k); M.tod = (uint32_t)(night_start() + L / 10);
                P.x = (float)lx_[3] + 0.5f; P.z = (float)lz_[3] + 0.5f; P.y = (float)ground_y(lx_[3], lz_[3]);
                signs_clear(); runner_sim(in0);
                M.day = (uint16_t)(day0 + k); M.tod = (uint32_t)(night_start() + L / 10);
                if (pass == 0 && k == 0) {                 /* the torch's place: an open grass column near */
                    for (int r = 3; r < 9 && tx < 0; r++) for (int a = 0; a < 8 && tx < 0; a++) {
                        int x = lx_[3] + (int)(r * cosf(a * 0.785f)), zz = lz_[3] + (int)(r * sinf(a * 0.785f)), y = colh_at(x, zz);
                        if (get(x, y - 1, zz) == GRASS) tx = x, ty = y, tz = zz;
                    }
                }
                if (pass == 1 && k == 0 && tx >= 0) { set_block(tx, ty, tz, TORCH); runner_sim(in0); }
                for (int dz = -2; dz <= 2; dz++) for (int dx = -2; dx <= 2; dx++) {
                    sign_see_t o;
                    if (tx >= 0 && worms_square(ffloor((float)tx / SIGN_G) + dx, ffloor((float)tz / SIGN_G) + dz, &o) && (ffloor(o.x) - tx) * (ffloor(o.x) - tx) + (ffloor(o.z) - tz) * (ffloor(o.z) - tz) <= 9)
                        { if (pass) after++; else before++; }
                }
            }
        if (tx >= 0) set_block(tx, ty, tz, AIR);
        printf("worms within 3 blocks of a torch's place in 40 rainy nights: %d without it, %d with it\n", before, after);
        CHECK(tx >= 0 && before > 0 && after == 0, "none by a torch (%d before, %d with it)", before, after);
        int picked = 0, gone = 0;
        {
            M.day = (uint16_t)day0; M.tod = (uint32_t)(night_start() + L / 10);
            P.x = (float)lx_[0] + 0.5f; P.z = (float)lz_[0] + 0.5f; P.y = (float)ground_y(lx_[0], lz_[0]);
            signs_clear(); runner_sim(in0);
            sign_see_t o; bool found = false;
            for (int k = 0; k < 8 && !found; k++) {
                M.day = (uint16_t)(day0 + k);
                for (int i = 0; i < WORM_GRID && !found; i++)
                    found = worms_see(i, &o) && ffloor(o.y) == colh_at(ffloor(o.x), ffloor(o.z));   /* an open one (no crown over) */
            }
            if (found) {
                uint16_t d = M.day;
                int n0 = inv_count(I_WORM);
                for (int a = 0; a < 8; a++) {              /* a side at its level */
                    P.x = o.x - 2.0f * cosf((float)a * 0.785f); P.z = o.z - 2.0f * sinf((float)a * 0.785f); P.y = (float)ground_y(ffloor(P.x), ffloor(P.z));
                    if (ffloor(P.y) == ffloor(o.y)) break;
                }
                float ex = o.x - P.x, ez = o.z - P.z, ey = o.y - 0.2f - (P.y + 1.6f);
                P.yaw = atan2f(ez, ex); P.pitch = atan2f(ey, sqrtf(ex * ex + ez * ez));
                input_t ip = {0}; ip.held = ip.pressed = BTN_R;
                float yaw = P.yaw, pitch = P.pitch, px = P.x, py = P.y, pz = P.z;
                runner_sim(ip);
                M.day = d; P.yaw = yaw; P.pitch = pitch; P.x = px; P.y = py; P.z = pz;
                picked = inv_count(I_WORM) - n0;
                sign_see_t o2; int gx = ffloor(o.x / SIGN_G), gz = ffloor(o.z / SIGN_G);
                gone = !worms_square(gx, gz, &o2);
                inv_take(I_WORM, inv_count(I_WORM));
            }
            printf("a worm picked up with a press: %s, %d into the bag, its square bare after: %s\n", found ? "found one" : "none found", picked, gone ? "yes" : "no");
            CHECK(picked == 1 && gone, "a press on a worm picks it up, and its square is bare after (%d, %d)", picked, gone);
        }
        /* a spade of grass: one in four with a shovel in hand, soil and weather make no difference; none with a bare hand */
        {
            int dig[2] = {0}, dn[2] = {0}, bare = 0;
            for (int z = 0; z < 4; z++) {
                world_load((float)lx_[z] + 0.5f, (float)lz_[z] + 0.5f);
                for (int i = 0; i < 400; i++) {
                    int x = lx_[z] - 20 + i % 40, zz = lz_[z] - 5 + i / 40, y = colh_at(x, zz) - 1, s = worms_soil(x, zz);
                    int r = s >= 140 ? 1 : s <= 100 ? 0 : -1;
                    if (r < 0 || get(x, y, zz) != GRASS) continue;
                    soil_hold = r ? SOIL_MAX : -SOIL_MAX;
                    for (int m = 0; m < 8; m++) {
                        M.mined = (uint32_t)(i * 8 + m);
                        P.inv[P.sel].id = I_SHOVEL1; P.inv[P.sel].n = 1; dig[r] += worm_dig(GRASS, x, y, zz); dn[r]++;
                        P.inv[P.sel].id = 0; P.inv[P.sel].n = 0; bare += worm_dig(GRASS, x, y, zz);
                    }
                }
            }
            float pr = dn[1] ? (float)dig[1] / (float)dn[1] : 0, pp = dn[0] ? (float)dig[0] / (float)dn[0] : 1;
            printf("a spade of grass turns up a worm: rich wet %.0f%% (%d), poor dry %.0f%% (%d); bare hand %d\n", 100 * pr, dn[1], 100 * pp, dn[0], bare);
            CHECK(dn[1] > 50 && dn[0] > 50 && pr >= 0.18f && pr <= 0.32f && pp >= 0.18f && pp <= 0.32f && bare == 0, "a shovel finds a worm 1 in 4 in any soil, a bare hand none (%.0f%%, %.0f%%, %d)", 100 * pr, 100 * pp, bare);
        }
        /* birds come down to the worm ground: by day in rain, 4 minutes in each land; of the sitting birds' frames,
           the share on a worm's block or next to it, against the share of ground squares that hold one */
        {
            long on = 0, sit = 0; uint32_t t0 = trail_at();
            for (int z = 0; z < 4; z++) {
                world_load((float)lx_[z] + 0.5f, (float)lz_[z] + 0.5f);
                climate_hold(200, 0); soil_hold = SOIL_MAX; M.day = (uint16_t)day0;
                for (int f = 0; f < 240 * TARGET_FPS; f++) {
                    P.x = (float)lx_[z] + 0.5f; P.z = (float)lz_[z] + 0.5f; P.y = (float)ground_y(lx_[z], lz_[z]); P.vx = P.vy = P.vz = 0; P.hp = 20; P.food = 20;
                    M.tod = (uint32_t)(L * 30 / 100);
                    runner_sim(in0);
                    if (f % 8) continue;
                    small_see_t b;
                    for (int i = 0; i < SMALL_N * 3; i++) {
                        if (!small_see(i, &b) || b.kind != SK_BIRD || b.wing || b.trunk) continue;
                        sit++;
                        sign_see_t o; bool near = false;
                        for (int dz = -1; dz <= 1 && !near; dz++) for (int dx = -1; dx <= 1 && !near; dx++)
                            near = worms_square(ffloor((float)b.hx / SIGN_G) + dx, ffloor((float)b.hz / SIGN_G) + dz, &o) && fabsf(o.x - (float)b.hx - 0.5f) <= 1.6f && fabsf(o.z - (float)b.hz - 0.5f) <= 1.6f;
                        on += near;
                    }
                }
            }
            int came = 0;
            for (uint32_t i = t0; i < trail_at(); i++) {
                trail_ev_t e = {0};
                svc_blob_read(TRAIL_BLOB, sizeof(trail_hdr_t) + (size_t)(i % TRAIL_CAP) * sizeof e, &e, sizeof e);
                came += e.kind == TK_WORM && (e.arg & 7) == 4;
            }
            float share = sit ? (float)on / (float)sit : 0;
            printf("birds on worm ground by day in rain: %d came down to it; %.0f%% of the sitting birds' time on a worm or beside it (worms by day in rain on %.1f%% of squares)\n", came, 100 * share, 100 * sh[W_RAIN_D]);
            CHECK(came >= 4 && share >= 0.3f, "thrushes and crows come down to worm ground (%d came, %.0f%% of their sitting on it)", came, 100 * share);
        }
        for (int pic = 0; pic < 2 && shots; pic++) {     /* pictures: the eye 2.5 blocks from the worm with most others round it, at dawn in the rain and on a soaked night by a held torch */
            uint32_t tod = (uint32_t)(pic ? L * 85 / 100 : L / 60);
            int best = -1, bd = 0, bl = 0; float bex = 0, bey = 0, bez = 0, bya = 0, bpi = 0;
            for (int z = 0; z < 4; z++) for (int k = 0; k < 6; k++) {
                world_load((float)lx_[z] + 0.5f, (float)lz_[z] + 0.5f);
                climate_hold(pic ? 0 : 200, 0); soil_hold = SOIL_MAX;
                P.x = (float)lx_[z] + 0.5f; P.z = (float)lz_[z] + 0.5f; P.y = (float)ground_y(lx_[z], lz_[z]);
                signs_clear(); M.day = (uint16_t)(day0 + k); M.tod = tod; runner_sim(in0); M.day = (uint16_t)(day0 + k); M.tod = tod;
                int g0x = ffloor(P.x / SIGN_G), g0z = ffloor(P.z / SIGN_G);
                for (int gz = g0z - 6; gz <= g0z + 6; gz++) for (int gx = g0x - 6; gx <= g0x + 6; gx++) {
                    sign_see_t o, q;
                    if (!worms_square(gx, gz, &o)) continue;
                    int n = 0;
                    for (int dz = -2; dz <= 2; dz++) for (int dx = -2; dx <= 2; dx++)
                        n += worms_square(gx + dx, gz + dz, &q) && fabsf(q.x - o.x) < 3 && fabsf(q.z - o.z) < 3 && fabsf(q.y - o.y) < 1;
                    if (n <= best) continue;
                    for (int a8 = 0; a8 < 16; a8++) {        /* a side with the eye on the ground at the worm's level and a clear sight; the view turned a little so the cross does not hide it */
                        float a = (float)a8 * 0.3927f, ex = o.x - 2.5f * cosf(a), ez = o.z - 2.5f * sinf(a), ey = (float)ground_y(ffloor(ex), ffloor(ez));
                        float vx = o.x - ex, vy = o.y + 0.05f - (ey + 1.6f), vz = o.z - ez, d = sqrtf(vx * vx + vy * vy + vz * vz);
                        if (fabsf(ey - o.y) >= 0.6f || ray_free(ex, ey + 1.6f, ez, vx / d, vy / d, vz / d, d) < d - 0.3f) continue;
                        best = n; bd = k; bl = z; bex = ex; bey = ey; bez = ez; bya = a + 0.2f; bpi = atan2f(vy, sqrtf(vx * vx + vz * vz)); break;
                    }
                }
            }
            if (best < 0) { printf("picture: no worm with a clear sight\n"); continue; }
            world_load((float)lx_[bl] + 0.5f, (float)lz_[bl] + 0.5f);
            if (pic) { P.inv[0] = (slot_t){TORCH, 1, 0}; P.sel = 0; }
            signs_clear();
            for (int f = 0; f < 6; f++) { M.day = (uint16_t)(day0 + bd); M.tod = tod; P.x = bex; P.y = bey; P.z = bez; P.yaw = bya; P.pitch = bpi; P.vx = P.vy = P.vz = 0; runner_sim(in0); }
            M.day = (uint16_t)(day0 + bd); M.tod = tod; P.x = bex; P.y = bey; P.z = bez; P.yaw = bya; P.pitch = bpi;
            toast_clear();
            shot_file(pic ? "worms_night" : "worms_rain");
            printf("picture: worms_%s, %d worms within 3 blocks of the one looked at\n", pic ? "night" : "rain", best);
            if (pic) P.inv[0] = (slot_t){0};
        }
        climate_hold(-1, -1); soil_hold = SOIL_FREE; hold_hour = false; hour = -1;
    }
    /* frogs and tadpoles (LIFE.md step 6): by a bank near each land's start, late spring by day, the player still 6
       blocks off: the frogs sitting on banks against the model (each bank 4..10 blocks off holds one a slot as often
       as frog_k, at most 2 at once: E[min(2, N)]); none away from water, none in winter; a walker within 3 blocks
       makes one plop in within a second, a sneak gets within 2 and takes it; the chorus on a warm wet night and none
       under 13 C; tadpoles in spring's warm shallows, none in summer */
    {
        int L = LK_DAY_LEN, day0 = SEASON_D * 3 / 4, banks[4][2], bday[4], sday[4] = {-1, -1, -1, -1}, nb = 0;
        uint32_t fr = 2000000;
        input_t in0 = {0};
        hold_hour = true;
        climate_hold(0, 0);
        double meas = 0, model = 0; long off = 0, sat = 0;
        for (int z = 0; z < 4; z++) {
            world_load((float)lx_[z] + 0.5f, (float)lz_[z] + 0.5f);
            int bk = -1, sk = 0;                   /* the land's best frog day of the year, and its best spring day (tadpoles) */
            for (int d = 0; d < YEAR_D; d++) {
                M.day = (uint16_t)d; int k = frog_k(lx_[z], lz_[z]);
                if (k > bk) bk = k, bday[nb] = d;
                if (k > sk && climate_warming(lx_[z], lz_[z])) sk = k, sday[nb] = d;
            }
            day0 = bday[nb];
            M.day = (uint16_t)day0; M.tod = (uint32_t)(L * 40 / 100);
            int bx = 0, bz = 0, bd = -1;
            for (int r = 6; r < 60 && bd < 0; r++) for (int a = 0; a < 8 * r && bd < 0; a++) {
                int x = lx_[z] + (int)lroundf((float)r * cosf((float)a * 6.2832f / (8 * r))), zz = lz_[z] + (int)lroundf((float)r * sinf((float)a * 6.2832f / (8 * r)));
                if (frog_k(x, zz) && (bd = t_bank(x, zz)) >= 0) bx = x, bz = zz;
            }
            if (bd < 0) {
                int w = 0, wb = 0, top; for (int r = 1; r < 60 && !w; r++) for (int dx = -r; dx <= r && !w; dx++) { int x = lx_[z] + dx, zz = lz_[z] - r; if (fish_depth(x, zz, &top)) w = r; }
                for (int r = 6; r < 60 && !wb; r++) for (int a = 0; a < 8 * r; a++) { int x = lx_[z] + (int)lroundf((float)r * cosf((float)a * 6.2832f / (8 * r))), zz = lz_[z] + (int)lroundf((float)r * sinf((float)a * 6.2832f / (8 * r))); if (t_bank(x, zz) >= 0) { wb = r; break; } }
                printf("frogs: no bank near the %s land's start (frog_k %d, %d C, season %d, water %d, bank %d)\n", zname[z], frog_k(lx_[z], lz_[z]), (climate_temp_now(lx_[z], lz_[z]) - T_FREEZE) / DEG, season_at(lx_[z], lz_[z], -1), w, wb); continue; }
            static const int dd[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            int px = bx - 6 * dd[bd][0], pz = bz - 6 * dd[bd][1];
            banks[nb][0] = bx; banks[nb][1] = bz; nb++;
            P.x = (float)px + 0.5f; P.z = (float)pz + 0.5f; P.y = (float)colh_at(px, pz); P.vx = P.vy = P.vz = 0;
            int k = frog_k(px, pz);
            double pr[3] = {1, 0, 0};                      /* P(N = 0, 1, 2 or more) over the banks 4..10 blocks off */
            int n = 0;
            for (int dz = -10; dz <= 10; dz++) for (int dx = -10; dx <= 10; dx++) {
                int e = dx * dx + dz * dz, d;
                if (e < 16 || e > 100 || (d = t_bank(px + dx, pz + dz)) < 0) continue;
                double p = (double)k / 65536 * (river_bed(px + dx + dd[d][0], pz + dz + dd[d][1]) ? 0.5 : 1);
                pr[2] = pr[2] + pr[1] * p; pr[1] = pr[1] * (1 - p) + pr[0] * p; pr[0] *= 1 - p; n++;
            }
            small_clear();
            long sum = 0, cnt = 0;
            for (int f = 0; f < 60 * 60 * TARGET_FPS; f++) {
                M.tod = (uint32_t)(L * 40 / 100);
                small_tick(fr++);
                if (f % 30) continue;
                small_see_t o;
                for (int i = 0; i < SMALL_SEE; i++) {
                    if (!small_see(i, &o) || o.kind != SK_FROG) continue;
                    if (o.medium == LM_GROUND) { sum++; off += t_bank(o.hx, o.hz) < 0; }
                }
                cnt++;
            }
            double m = (double)sum / (double)cnt, e2 = pr[1] + 2 * pr[2];
            printf("frogs by the %s land's bank (%d, %d) on day %d: frog_k %d, %d banks 4-10 off, %.2f sitting on average, model %.2f\n", zname[z], bx, bz, day0, k, n, m, e2);
            meas += m; model += e2; sat++;
        }
        CHECK(sat >= 2 && model > 0.1 && meas >= 0.6 * model && meas <= 1.25 * model, "frogs on banks as the model gives (%.2f sitting, model %.2f, %ld lands)", meas / (sat ? sat : 1), model / (sat ? sat : 1), sat);
        CHECK(off == 0, "every frog sits on a bank by water (%ld not)", off);
        /* none away from water; none in winter */
        long dry = 0, cold = 0; int dz0 = 0;
        for (int z = 0; z < 4; z++) {
            world_load((float)lx_[z] + 0.5f, (float)lz_[z] + 0.5f);
            int px = lx_[z], pz = lz_[z], wet = 0, top;
            for (int dz = -16; dz <= 16 && !wet; dz++) for (int dx = -16; dx <= 16 && !wet; dx++) wet = fish_depth(px + dx, pz + dz, &top) > 0;
            if (wet) continue;
            dz0++;
            P.x = (float)px + 0.5f; P.z = (float)pz + 0.5f; P.y = (float)colh_at(px, pz); small_clear(); small_frogs = 0;
            int bd = 0, bk = -1;
            for (int d = 0; d < YEAR_D; d++) { M.day = (uint16_t)d; if (frog_k(px, pz) > bk) bk = frog_k(px, pz), bd = d; }
            for (int f = 0; f < 10 * 60 * TARGET_FPS; f++) { M.day = (uint16_t)bd; M.tod = (uint32_t)(L * 40 / 100); small_tick(fr++); }
            dry += small_frogs;
        }
        for (int b = 0; b < nb; b++) {
            world_load((float)banks[b][0] + 0.5f, (float)banks[b][1] + 0.5f);
            P.x = (float)banks[b][0] - 5.5f; P.z = (float)banks[b][1] + 0.5f; P.y = (float)colh_at(ffloor(P.x), ffloor(P.z)); small_clear(); small_frogs = 0;
            for (int f = 0; f < 10 * 60 * TARGET_FPS; f++) { M.day = (uint16_t)(3 * SEASON_D + SEASON_D / 2); M.tod = (uint32_t)(L * 40 / 100); small_tick(fr++); }
            cold += small_frogs;
        }
        small_frogs = 0;
        printf("frogs come away from water (%d dry lands, 10 min): %ld; by the banks in midwinter: %ld\n", dz0, dry, cold);
        CHECK(dz0 > 0 && dry == 0, "no frog away from water (%ld in %d dry lands)", dry, dz0);
        CHECK(nb > 0 && cold == 0, "no frog in winter (%ld)", cold);
        /* the plop: walk (0.143 a frame) or sneak (0.043) straight at a frog from 7 blocks on its level */
        int wt = 0, wok = 0, st = 0, sok = 0, took = 0;
        float wsum = 0, ssum = 0;
        for (int b = 0; b < nb; b++) {
            world_load((float)banks[b][0] + 0.5f, (float)banks[b][1] + 0.5f);
            for (int t = 0; t < 120 / nb; t++) {
                bool sneak = t & 1;
                P.x = (float)banks[b][0] + 0.5f; P.z = (float)banks[b][1] + 0.5f; P.y = (float)colh_at(banks[b][0], banks[b][1]); P.vx = P.vz = 0;
                small_clear();
                small_see_t o; bool got = false;
                for (int f = 0; f < 120 * TARGET_FPS && !got; f++) {   /* stand 6 blocks back till a frog sits */
                    M.day = (uint16_t)bday[b]; M.tod = (uint32_t)(L * 40 / 100);
                    float a = (float)t * 0.7f;
                    P.x = (float)banks[b][0] + 0.5f + 6 * cosf(a); P.z = (float)banks[b][1] + 0.5f + 6 * sinf(a); P.y = (float)colh_at(ffloor(P.x), ffloor(P.z));
                    small_tick(fr++);
                    for (int i = 0; i < SMALL_SEE && !got; i++) got = small_see(i, &o) && o.kind == SK_FROG && o.medium == LM_GROUND;
                }
                if (!got) continue;

                float fx = (float)o.hx + 0.5f, fz = (float)o.hz + 0.5f, ex = P.x - fx, ez = P.z - fz, e = sqrtf(ex * ex + ez * ez);
                ex /= e; ez /= e;
                float d = 7, v = sneak ? 0.043f : 0.143f, at = -1;
                int pl0 = small_plops;
                bool level = true;
                for (int f = 0; f < 400 && d > 0.8f; f++) {
                    P.x = fx + ex * d; P.z = fz + ez * d; P.vx = -ex * v; P.vz = -ez * v;
                    P.y = (float)colh_at(ffloor(P.x), ffloor(P.z));
                    if (fabsf(P.y - o.y) >= 2.5f) { level = false; break; }
                    small_tick(fr++);
                    if (!small_frog_at(o.hx, o.hz)) { at = small_plops > pl0 ? d : -2; break; }   /* -2: its time on the bank was up */
                    if (sneak && d < 1.9f && small_frog_take(o.hx, ffloor(o.y) - 1, o.hz)) { took++; at = 0; break; }
                    d -= v;
                }
                P.vx = P.vz = 0;
                if (!level || at == -2) continue;
                if (sneak) { st++; sok += at < 2.0f; ssum += at < 0 ? 7 : at; }
                else { wt++; wok += at <= 3.0f && at >= 3.0f - v * TARGET_FPS; wsum += at; }
            }
        }
        printf("a frog plops in: walking at %.1f blocks on average (%d of %d within a second of 3), sneaking %.1f (%d of %d within 2, %d taken)\n",
               wt ? wsum / wt : 0, wok, wt, st ? ssum / st : 0, sok, st, took);
        CHECK(wt >= 6 && wok >= 0.9f * wt, "a walker within 3 blocks: it plops in within a second (%d of %d)", wok, wt);
        CHECK(st >= 6 && sok >= 0.9f * st && took >= 0.5f * st, "a sneak gets within 2 and can take it (%d of %d, %d taken)", sok, st, took);
        /* the chorus: a minute at night 10 blocks from the bank, rain held, on nights through spring and summer */
        int warm_n = 0, warm_h = 0, cold_n = 0, cold_h = 0;
        for (int b = 0; b < nb; b++) {
            world_load((float)banks[b][0] + 0.5f, (float)banks[b][1] + 0.5f);
            climate_hold(200, 0);
            for (int k = 0; k < 16; k++) {
                int day = SEASON_D / 4 + k * SEASON_D * 5 / 64, x = banks[b][0] - 10, zz = banks[b][1];
                M.day = (uint16_t)day; M.tod = (uint32_t)(night_start() + L / 10);
                hour = (int)M.tod;
                P.x = (float)x + 0.5f; P.z = (float)zz + 0.5f; P.y = (float)ground_y(x, zz);
                int t = (climate_temp_now(banks[b][0], banks[b][1]) - T_FREEZE) / DEG, sn = season_at(banks[b][0], banks[b][1], -1);
                ambience_reset(); small_clear();
                for (int f = 0; f < 60 * TARGET_FPS; f++) { M.day = (uint16_t)day; P.x = (float)x + 0.5f; P.z = (float)zz + 0.5f; P.vx = P.vz = 0; runner_sim(in0); }
                int n = ambience_played(AMB_FROG);
                if (sn > SUMMER) continue;
                if (t >= 15) warm_n++, warm_h += n;
                else if (t <= 10) cold_n++, cold_h += n;
            }
        }
        climate_hold(0, 0); hour = -1;
        printf("the frog chorus at night in rain, 10 blocks from the water: %.1f calls a minute on %d warm nights (15 C up at the bank), %.1f on %d cold ones (10 C down)\n",
               warm_n ? (float)warm_h / warm_n : 0, warm_n, cold_n ? (float)cold_h / cold_n : 0, cold_n);
        CHECK(warm_n > 0 && warm_h >= 10 * warm_n, "frogs call on warm wet nights: 10 a minute or more (%d on %d nights)", warm_h, warm_n);
        CHECK(cold_n > 0 && cold_h == 0, "none under 13 C (%d on %d nights)", cold_h, cold_n);
        /* tadpoles: the fish seen by the banks in spring and in summer */
        long tads[2] = {0}, deep = 0;
        for (int b = 0; b < nb; b++) {
            world_load((float)banks[b][0] + 0.5f, (float)banks[b][1] + 0.5f);
            for (int s = 0; s < 2; s++) for (int k = 0; k < 6; k++) {
                if (!s && sday[b] < 1) continue;
                P.x = (float)banks[b][0] + 0.5f; P.z = (float)banks[b][1] + 0.5f; P.y = (float)colh_at(banks[b][0], banks[b][1]);
                hour = L * 40 / 100;
                for (int f = 0; f < 20 * 30; f++) {
                    M.day = (uint16_t)(s ? WARMEST + 3 + k % 2 * 4 : sday[b] - k % 2);
                    runner_sim(in0);
                    if (f < 30 || f % 30) continue;   /* (a second for the last day's to go) */
                    fish_see_t o;
                    for (int i = 0; i < FISH_SEE; i++) if (fish_see(i, &o) && o.kind == FV_TADS) { tads[s]++; deep += (o.look & 15) > 2; }
                }
            }
        }
        printf("tadpole clouds seen by the banks: %ld while the year warms, %ld after its warmest day\n", tads[0], tads[1]);
        CHECK(tads[0] > 0 && tads[1] == 0 && deep == 0, "tadpoles in the shallows while the year warms, none after its peak (%ld, %ld, %ld deep)", tads[0], tads[1], deep);
        /* pictures: a frog on its bank 3 blocks off, the same one plopping in as a walker comes on, tadpoles at the feet */
        for (int b = nb - 1; shots && b >= 0 && b >= nb - 1; b--) {
            world_load((float)banks[b][0] + 0.5f, (float)banks[b][1] + 0.5f);
            climate_hold(0, 0); hour = L * 35 / 100;
            small_see_t o; bool got = false;
            float a = 0;
            for (int t = 0; t < 16 && !got; t++) {
                a = (float)t * 0.7f;
                small_clear();
                for (int f = 0; f < 90 * TARGET_FPS && !got; f++) {
                    M.day = (uint16_t)bday[b];
                    P.x = (float)banks[b][0] + 0.5f + 5 * cosf(a); P.z = (float)banks[b][1] + 0.5f + 5 * sinf(a); P.y = (float)ground_y(ffloor(P.x), ffloor(P.z)); P.vx = P.vz = 0;
                    runner_sim(in0);
                    for (int i = 0; i < SMALL_SEE && !got; i++) got = small_see(i, &o) && o.kind == SK_FROG && o.medium == LM_GROUND;
                }
                if (!got) continue;
                got = false;                       /* an eye 3.2 blocks off on its level with a clear sight */
                for (int a8 = 0; a8 < 16 && !got; a8++) {
                    float c = (float)a8 * 0.3927f, ex = o.x - 3.2f * cosf(c), ez = o.z - 3.2f * sinf(c), ey = (float)ground_y(ffloor(ex), ffloor(ez));
                    float vx = o.x - ex, vy = o.y + 0.1f - (ey + 1.6f), vz = o.z - ez, d = sqrtf(vx * vx + vy * vy + vz * vz);
                    if (fabsf(ey - o.y) >= 1.2f || ray_free(ex, ey + 1.6f, ez, vx / d, vy / d, vz / d, d) < d - 0.4f) continue;
                    P.x = ex; P.y = ey; P.z = ez; P.yaw = c + 0.15f; P.pitch = atan2f(vy, sqrtf(vx * vx + vz * vz)); a = c; got = true;
                }
            }
            if (!got) { printf("picture: no frog with a clear sight\n"); break; }
            float ex = P.x, ey = P.y, ez = P.z, ya = P.yaw, pi = P.pitch;
            for (int f = 0; f < 4; f++) { P.x = ex; P.y = ey; P.z = ez; P.yaw = ya; P.pitch = pi; P.vx = P.vz = 0; runner_sim(in0); }
            P.x = ex; P.y = ey; P.z = ez; P.yaw = ya; P.pitch = pi; toast_clear();
            shot_file("frog_bank");
            int n = 0;                             /* walk on at it till it goes in, then 8 frames for the ring */
            for (; n < 60 && small_frog_at(o.hx, o.hz); n++) {
                ex += 0.143f * cosf(a); ez += 0.143f * sinf(a);
                P.x = ex; P.y = ey; P.z = ez; P.yaw = ya; P.pitch = pi; P.vx = 0.143f * cosf(a); P.vz = 0.143f * sinf(a);
                small_tick(fr++);
            }
            for (int f = 0; f < 8; f++) { P.x = ex; P.y = ey; P.z = ez; P.yaw = ya; P.pitch = pi; P.vx = P.vz = 0; runner_sim(in0); }
            P.x = ex; P.y = ey; P.z = ez; P.yaw = ya; P.pitch = pi; toast_clear();
            shot_file("frog_plop");
            printf("picture: frog_bank, frog_plop (in after %d steps)\n", n);
            if (sday[b] < 1) break;
            got = false;                           /* tadpoles: stand by the bank on its spring day till a cloud shows, look down at it */
            fish_see_t q;
            for (int f = 0; f < 120 * TARGET_FPS && !got; f++) {
                M.day = (uint16_t)sday[b];
                P.x = (float)banks[b][0] + 0.5f; P.z = (float)banks[b][1] + 0.5f; P.y = (float)ground_y(banks[b][0], banks[b][1]); P.vx = P.vz = 0;
                runner_sim(in0);
                for (int i = FISH_RINGS + 2; i < FISH_SEE && !got; i++) got = fish_see(i, &q) && q.kind == FV_TADS && q.s > 0.7f;
            }
            if (!got) { printf("picture: no tadpoles\n"); break; }
            for (int a8 = 0; a8 < 16; a8++) {
                float c = (float)a8 * 0.3927f, x = q.x - 2.2f * cosf(c), z = q.z - 2.2f * sinf(c), y = (float)ground_y(ffloor(x), ffloor(z));
                if (y < q.y - 0.2f || y > q.y + 1.5f) continue;
                P.x = x; P.y = y; P.z = z; P.yaw = c; P.pitch = atan2f(q.y - (y + 1.6f), 2.2f); break;
            }
            ex = P.x; ey = P.y; ez = P.z; ya = P.yaw; pi = P.pitch;
            for (int f = 0; f < 4; f++) { M.day = (uint16_t)sday[b]; P.x = ex; P.y = ey; P.z = ez; P.yaw = ya; P.pitch = pi; P.vx = P.vz = 0; runner_sim(in0); }
            P.x = ex; P.y = ey; P.z = ez; P.yaw = ya; P.pitch = pi; toast_clear();
            shot_file("tadpoles");
            printf("picture: tadpoles\n");
        }
        fish_clear(); small_clear();
        climate_hold(-1, -1); hold_hour = false; hour = -1;
    }
    /* bats and moths (LIFE.md step 7): on summer evenings by each land's start, dry: the first bat 20-35 game minutes
       after sunset (R10; a 32-frame step and a roll on top: 40 at most), none before, none by day, in rain or under
       5 C; their spots over water more often than the water's share of the ground round; out of a cave mouth near; moths
       only at a light, on warm nights, and bats hunting there; the bites where they fall in */
    {
        int L = LK_DAY_LEN, M1 = L / 1440, nev = 0, early = 0, late = 0, none = 0, cold_n = 0, cold_b = 0, day_b = 0, rain_b = 0, rk_n[3] = {0}, out_n = 0, out_roost = 0;
        uint32_t fr = 3000000;
        long spots = 0, wet_spots = 0;
        long bat_snd = 0, pre_snd = 0;                 /* bat sounds heard on the evenings; heard before the first bat came out */
        double share = 0;                              /* the water's share of the ground round each land, by its bat sightings */
        hold_hour = true;
        for (int z = 0; z < 4; z++) {
            world_load((float)lx_[z] + 0.5f, (float)lz_[z] + 0.5f);
            int px = lx_[z], pz = lz_[z], wx = 0, wz = 0, top;
            long ring = 0, wet_ring = 0, sp0 = spots;
            for (int r = 1; r < 40 && !wx; r++) for (int a = 0; a < 8 * r; a++) {   /* the nearest water: stand 6 blocks off it */
                int x = px + (int)lroundf((float)r * cosf((float)a * 6.2832f / (8 * r))), zz = pz + (int)lroundf((float)r * sinf((float)a * 6.2832f / (8 * r)));
                if (fish_depth(x, zz, &top)) { wx = x; wz = zz; break; }
            }
            if (wx) {
                float d = sqrtf((float)((wx - px) * (wx - px) + (wz - pz) * (wz - pz)));
                px = wx - (int)lroundf(6 * (float)(wx - px) / d); pz = wz - (int)lroundf(6 * (float)(wz - pz) / d);
                world_load((float)px + 0.5f, (float)pz + 0.5f);
            }
            for (int e = 0; e < 26; e++) {
                int day = e < 24 ? WARMEST - 12 + e : 3 * SEASON_D + SEASON_D / 2 + e;   /* 24 summer evenings, two midwinter */
                M.day = (uint16_t)day;
                P.x = (float)px + 0.5f; P.z = (float)pz + 0.5f; P.y = (float)colh_at(px, pz); P.vx = P.vy = P.vz = 0;
                M.tod = (uint32_t)(night_start() + 30 * M1);
                int c = (climate_temp_now(px, pz) - T_FREEZE) / DEG, b0 = small_bats, bn = small_bats, first = -1;   /* (the warmth as the bats come out) */
                small_clear(); climate_hold(0, 0); mood.night = true;
                int snd0 = ambience_played(AMB_BAT);
                for (int t = night_start() - 30 * M1; t < night_start() + 240 * M1; t++) {
                    M.tod = (uint32_t)t;
                    small_tick(fr++);
                    if (small_bats == b0 && ambience_played(AMB_BAT) > snd0) pre_snd++;
                    if (first < 0 && small_bats > b0) first = (t - night_start()) / M1;
                    if (small_bats > bn) {                 /* one came out: from the roost, where one is near */
                        int rx, rz, rk = small_roost(&rx, &rz);
                        bn = small_bats;
                        if (rk && (rx - px) * (rx - px) + (rz - pz) * (rz - pz) <= 24 * 24) {
                            small_see_t o;
                            bool at = false;
                            out_n++;
                            for (int i = 0; i < SMALL_N * 3; i++)
                                if (small_see(i, &o) && o.kind == SK_BAT && fabsf(o.x - (float)rx - 0.5f) < 2 && fabsf(o.z - (float)rz - 0.5f) < 2) at = true;
                            out_roost += at;
                        }
                    }
                    if (fr % 32) continue;
                    small_see_t o;
                    for (int i = 0; i < SMALL_N * 3; i++)
                        if (small_see(i, &o) && o.kind == SK_BAT && fr % 96 == 0) { int top; spots++; wet_spots += fish_depth(o.hx, o.hz, &top) > 0; }
                }
                bat_snd += ambience_played(AMB_BAT) - snd0;
                if (e == 0) {                              /* the ground round: the share of water among the columns a bat may feed over */
                    for (int k = 0; k < 4000; k++) {
                        uint32_t g = hash4(k, z, 7, 0xBA0);
                        float a = (float)(g & 1023) * (6.2832f / 1024), r = (float)(5 + (g >> 10) % 10);
                        int bx = ffloor(P.x + cosf(a) * r), bz = ffloor(P.z + sinf(a) * r), top, gy = colh_at(bx, bz), b = gy > 0 && gy < WH ? get(bx, gy - 1, bz) : AIR;
                        if (fish_depth(bx, bz, &top)) { ring++; wet_ring++; }
                        else if (b == GRASS || b == DIRT || b == SAND || b == SNOW || b == GRAVEL || b == FARMLAND) ring++;
                    }
                }
                { int rx, rz; rk_n[small_roost(&rx, &rz)]++; }
                if (c < 5) { cold_n++; cold_b += small_bats - b0; continue; }
                if (c < 12) continue;
                nev++;
                if (first < 0) none++;
                else if (first < 20) early++;
                else if (first > 40) late++;
            }
            if (ring) share += (double)(spots - sp0) * wet_ring / ring;
            /* by day and in rain, a summer day */
            int b0 = small_bats;
            small_clear(); climate_hold(0, 0);
            for (int f = 0; f < 20 * 60 * TARGET_FPS; f++) { M.day = WARMEST; M.tod = (uint32_t)(L * 20 / 100 + f / 8); small_tick(fr++); }
            day_b += small_bats - b0; b0 = small_bats;
            small_clear(); climate_hold(200, 0);
            for (int f = 0; f < 20 * 60 * TARGET_FPS; f++) { M.day = WARMEST; M.tod = (uint32_t)(night_start() + 30 * M1 + f / 4); small_tick(fr++); }
            rain_b += small_bats - b0;
        }
        climate_hold(0, 0);
        printf("bats on %d warm summer evenings: the first before 20 min %d, after 40 %d, none %d; %d on %d cold evenings, %d by day, %d in rain\n",
               nev, early, late, none, cold_b, cold_n, day_b, rain_b);
        CHECK(nev >= 24 && early == 0 && late + none <= nev / 8, "the first bat 20-40 game minutes after sunset on a warm evening (%d of %d, %d early)", nev - late - none - early, nev, early);
        printf("bat sounds heard on the evenings: %ld, before the first bat came out: %ld\n", bat_snd, pre_snd);
        CHECK(bat_snd > 0 && pre_snd == 0, "a bat in the air is heard at night and none before one is out (%ld heard, %ld before)", bat_snd, pre_snd);
        CHECK(cold_n > 0 && cold_b == 0 && day_b == 0 && rain_b == 0, "none under 5 C, by day or in rain (%d, %d, %d)", cold_b, day_b, rain_b);
        float ws = spots ? (float)wet_spots / spots : 0, wr = spots ? (float)(share / spots) : 0;
        printf("bats over water: %.0f%% of %ld sightings, water %.0f%% of the open ground round\n", 100 * ws, spots, 100 * wr);
        CHECK(spots >= 20 && (wr < 0.02f || ws >= 1.5f * wr), "more over water than its share of the ground (%.0f%% against %.0f%%)", 100 * ws, 100 * wr);
        printf("roosts by the evening's end: a cave mouth %d, an old tree %d, none %d of %d; bats out with one within 24 blocks: %d of %d from it\n",
               rk_n[2], rk_n[1], rk_n[0], 4 * 26, out_roost, out_n);
        CHECK(rk_n[1] + rk_n[2] > 0 && out_n > 0 && out_roost * 10 >= out_n * 9, "bats come out of a roost near (%d of %d)", out_roost, out_n);
        /* moths at a light: a torch on open ground by the first land's start on a warm night and on a cold one; none
           with no light; bats at it; and fish: the bites where its moths fall in */
        {
            int z = 0, px = lx_[z], pz = lz_[z];
            world_load((float)px + 0.5f, (float)pz + 0.5f);
            int tx = px + 3, tz = pz, ty = colh_at(tx, tz);
            M.day = WARMEST; int c = (climate_temp_now(px, pz) - T_FREEZE) / DEG;
            long seen[2] = {0}, far = 0, unlit = 0, at_light = 0, bat_n = 0;
            for (int pass = 0; pass < 3; pass++) {             /* 0 no light, 1 a warm night with a torch, 2 a cold one */
                if (pass == 1) set_block(tx, ty, tz, TORCH);
                int day = pass < 2 ? WARMEST : 3 * SEASON_D + SEASON_D / 2;
                small_clear(); climate_hold(0, 0);
                for (int f = 0; f < 20 * 60 * TARGET_FPS; f++) {
                    M.day = (uint16_t)day; M.tod = (uint32_t)(night_start() + 40 * M1 + f / 4);
                    P.x = (float)px + 0.5f; P.z = (float)pz + 0.5f; P.y = (float)colh_at(px, pz);
                    small_tick(fr++);
                    if (f % 30) continue;
                    small_see_t o;
                    for (int i = 0; i < SMALL_SEE; i++) {
                        if (!small_see(i, &o)) continue;
                        if (o.kind == SK_BAT) { bat_n += pass == 1; at_light += pass == 1 && abs(o.hx - tx) + abs(o.hz - tz) == 0; }
                        if (o.kind != SK_MOTH) continue;
                        if (pass == 0) unlit++;
                        else seen[pass - 1]++;
                        float dx = o.x - tx - 0.5f, dz = o.z - tz - 0.5f;
                        far += dx * dx + dz * dz > 1.6f * 1.6f;
                    }
                }
            }
            set_block(tx, ty, tz, AIR);
            printf("moths at a torch: %ld seen a second on a warm night (%d C), %ld on a cold one, %ld with no light, %ld more than 1.6 blocks off; bats there %ld of %ld\n",
                   seen[0], c, seen[1], unlit, far, at_light, bat_n);
            CHECK(seen[0] > 0 && unlit == 0 && far == 0, "moths only at a light (%ld at it, %ld with none, %ld off it)", seen[0], unlit, far);
            CHECK(seen[1] == 0, "none on a cold night (%ld)", seen[1]);
            CHECK(at_light > 0, "bats hunt at the light (%ld of %ld sightings)", at_light, bat_n);
        }
        climate_hold(-1, -1); hold_hour = false; hour = -1;
        small_clear();
    }
    life8();
    cave_walk();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
