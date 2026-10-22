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
#include "../games/lightkeep/lightkeep.h"
#include "../games/lightkeep/render_int.h"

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
            if (m->type && m->type != MOB_GLOOM && !m->pet && !m->dying && !round) {   /* round: one clearly seen by a walker looking about */
                float bw = 0.6f, bh, d = sqrtf((m->x - e.x) * (m->x - e.x) + (m->z - e.z) * (m->z - e.z));
                if (kind_drawn(m->type)) kind_size(m->type, m->gene, m->home, &bw, &bh);
                round = bw * (float)(LK_VIEW_W / 2) / (e.th * d) >= BEAST_PX && in_sight(&e, m->x, m->y + 0.4f, m->z);
                calm = round && !m->flee;      /* grazing or looking up, not running */
                if (round && hold_hour && hour < LK_DAY_LEN / 2 && hour > LK_DAY_LEN / 10) { static int dn; if (++dn % 200 == 0) fprintf(stderr, "DBGR type %d pad3 %d pad4 %d d %.0f land %d\n", m->type, m->pad3, m->pad4, d, land_stage(ffloor(m->x), ffloor(m->z))); }
            }
            bool v = m->type && m->type != MOB_GLOOM && !m->pet && !m->dying && in_view(&e, m->x, m->y + 0.4f, m->z);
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

int main(int argc, char **argv)
{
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
    float newk = 0;                                         /* LIFE.md step 3: the four new slots are theirs, and none come yet (steps 6-9) */
    for (int z = 0; z < 4; z++) for (int k = SK_FROG; k < SK_N; k++) newk += s[z].sk[k] + su[z].sk[k] + ev[z].sk[k] + wi[z].sk[k];
    CHECK(newk == 0, "no frog, bat, dragonfly, heron or mouse comes before its own step (%.1f%%)", 100 * newk);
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
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
