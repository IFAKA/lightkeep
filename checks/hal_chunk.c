/*
 * hal_chunk.c - build/chunk SCENE [frames] [dir]: the world must never show a hole while the player moves. The Pico's frame (game_update,
 * game_plan, game_job, a full draw) on a walk or a flight across many rows and columns; every frame the streaming's backlog is counted in the
 * columns inside the view (LK_MAX_DIST blocks round the player: what a ray can reach) that are not made yet, and, with CHUNK_TRUTH=1, the
 * picture is compared with the one drawn after the window is finished (world_stream_flush): the pixels that differ are a hole that showed.
 * Scenes: walk walkturn fly flyturn flydiag flyfast (creative, up to the sprint) bounce (back and forth over a row boundary).
 * Holds: no frame has a column inside the view not made, and (CHUNK_TRUTH) no frame differs from the finished window.
 * dir: PPMs of the frames with a hole (up to 8) and of every 60th frame.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "hal.h"
#include "game.h"
#include "gfx.h"
#include "svc_mem.h"
#include "runner.h"
#include "lightkeep.h"

uint32_t hal_time_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u);
}
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
unsigned lk_chunk_seed = 2;   /* (build/chunkcave: the world of CHUNK_SEED) */
uint32_t svc_update_insns(void) { return 300000u; }

extern uint32_t render_edge_ends, render_stray_ends, render_far_calls, render_far_steps, render_far_hits;
extern int32_t render_pr_t[RW * RH];
extern uint8_t render_pr_k[RW * RH];
extern uint8_t far_fog, gov_far;
extern int render_nofar, render_cave_old;
extern uint32_t render_far_cave_lit;
static uint16_t fb[SCREEN_W * SCREEN_H], fb2[SCREEN_W * SCREEN_H];

static void ppm(const char *dir, const char *sc, int f, const uint16_t *px, const char *tag)
{
    char path[256];
    snprintf(path, sizeof path, "%s/%s-%s%04d.ppm", dir, sc, tag, f);
    FILE *o = fopen(path, "wb");
    if (!o) return;
    fprintf(o, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t p = px[i];
        unsigned char c[3] = {(unsigned char)((p >> 11) << 3), (unsigned char)(((p >> 5) & 63) << 2), (unsigned char)((p & 31) << 3)};
        fwrite(c, 1, 3, o);
    }
    fclose(o);
}

int main(int argc, char **argv)
{
    spawn_plain_only = true;                               /* this check pins a seed's old start: the plain one, with no tree asked (PLAN 19.8 step 9) */
    if (argc > 1 && !strcmp(argv[1], "--ram-check")) return runner_ram_check();
    const char *sc = argc > 1 ? argv[1] : "walk";
    int frames = argc > 2 ? atoi(argv[2]) : 440;
    const char *dir = argc > 3 ? argv[3] : NULL;
    int truth = getenv("CHUNK_TRUTH") != NULL, fly = strncmp(sc, "fly", 3) == 0 || !strcmp(sc, "bounce");
    if (strcmp(sc, "walk") && strcmp(sc, "walkturn") && !fly && strcmp(sc, "walkdiag")) { fprintf(stderr, "scene: walk walkturn walkdiag fly flyturn flydiag flyfast bounce\n"); return 2; }
    FILE *raw = getenv("CHUNK_RAW") ? fopen(getenv("CHUNK_RAW"), "wb") : NULL;   /* every frame's pixels, to compare two builds (a larger window) */
    FILE *ref = getenv("CHUNK_REF") ? fopen(getenv("CHUNK_REF"), "rb") : NULL;
    int refd = 0, refmax = 0, refat = -1;
    float boost = getenv("CHUNK_BOOST") ? (float)atof(getenv("CHUNK_BOOST")) : 1.0f;
    if (getenv("CHUNK_SEED")) lk_chunk_seed = (unsigned)atoi(getenv("CHUNK_SEED"));
    game_init();
    int bad = 0, badpx = 0, worst = 0, worst_all = 0, first = -1, last = -1, shown = 0, rows_late = 0, prevhole = 0, run = 0, longest = 0;
    long sum = 0; int edge_frames = 0; uint32_t edge_max = 0, stray_max = 0; int stray_frames = 0, stray_first = -1; int edge_at = -1;
    uint16_t prev = 0;
    int sky_cols = 0, sky_frames = 0, sky_first = -1, sky_fog = 0;   /* (a hard edge: ground that ends under a sky the ray of which must have met ground before the fog is whole) */
    int cave_lit_frames = 0, cave_lit_first = -1; uint32_t cave_lit_max = 0;   /* (far ground drawn, lit, for a ray that starts under rock) */
    int cave_sky_frames = 0, cave_sky_max = 0, cave_sky_first = -1;
    int faroff = getenv("CHUNK_FAROFF") != NULL;
    unsigned long far_calls = 0, far_steps = 0, far_hits = 0; int far_fr = 0, far_hit_frames = 0;
    for (int f = 0; f < frames; f++) {
        input_t in; memset(&in, 0, sizeof in);
        if (fly && (f == 4 || f == 8)) in.held |= BTN_A;
        if (f > 20 || !fly) { in.ly = 127; if (!strcmp(sc, "flyturn") || !strcmp(sc, "walkturn")) in.rx = 100; if (!strcmp(sc, "flydiag") || !strcmp(sc, "walkdiag")) in.lx = 127; }
        if (!strcmp(sc, "bounce")) in.ly = (f / 60) % 2 ? -127 : 127;
        if (!strcmp(sc, "flyfast")) in.held |= BTN_A;   /* (held A: up, the sprint is the game's own) */
        in.pressed = (uint16_t)(in.held & ~prev); prev = in.held;
        float bx = P.x, bz = P.z;
        game_update(&in);
        if (boost > 1.0f && f > 20) { P.x += (P.x - bx) * (boost - 1.0f); P.z += (P.z - bz) * (boost - 1.0f); }   /* (CHUNK_BOOST=1.9: a glider's 8 blocks/s, 2.5: 10.8; no collision, the world's stream only) */
        if (getenv("CHUNK_MOOD") && f >= 20) mood.cave = (uint8_t)atoi(getenv("CHUNK_MOOD"));   /* (a cave with a shaft or a ravine in reach: the far view is on) */
        dirty_t d; d.n = 0;
        game_plan(&d);
        game_job();
        int un, pk, un2, pk2;
        world_unmade(P.x, P.z, LK_MAX_DIST, &un, &pk);
        world_unmade(P.x, P.z, WIN, &un2, &pk2);
        if (faroff && f >= 60) { gov_far = 0; if (getenv("CHUNK_FOG56")) { far_fog = 56; render_nofar = 1; } }   /* (the far view dropped for good: the fog must close in to the window's edge by itself) */
        memset(render_pr_k, 0, sizeof render_pr_k);
        render_far_cave_lit = 0;
        render_cave_old = getenv("CHUNK_CAVEOLD") != NULL;   /* (the far ground lit from under rock, as before) */
        render_edge_ends = render_stray_ends = render_far_calls = render_far_steps = render_far_hits = 0;
        game_render_full(fb);
        if (f >= 30) { far_calls += render_far_calls; far_steps += render_far_steps; far_hits += render_far_hits; far_fr++; if (render_far_hits) far_hit_frames++; }
        if (f >= 30) {
            /* every column of the picture, bottom up: the first sky ray over ground. It must not be a ray that has ground to meet (steep), and the last ground must be in the whole fog (t near the fog's end) */
            int skc = 0;
            for (int i = 0; i < RW; i++)
                for (int j = RH - 2; j >= 0; j--) {
                    uint8_t k = render_pr_k[j * RW + i];
                    if (k < 2 || render_pr_k[(j + 1) * RW + i] != 1) continue;
                    if (k == 4) skc++;
                    break;
                }
            if (skc) { sky_frames++; sky_cols += skc; if (sky_first < 0) { sky_first = f; sky_fog = far_fog; } if (dir && sky_frames <= 3) ppm(dir, sc, f, fb, "edge"); }
        }
        if (f >= 30 && getenv("CHUNK_CAVE")) {   /* a cave: the roof is rock all round, so a ray that meets nothing ends in the dark, never in the sky (k 2..4) */
            int sk = 0;
            for (int i = 0; i < RW * RH; i++) sk += render_pr_k[i] >= 2 && render_pr_k[i] != 5 && render_pr_k[i] <= 4;
            if (getenv("CHUNK_SKYLOG")) printf("f%d cave %d y %.1f sky rays %d\n", f, mood.cave, (double)P.y, sk);
            if (mood.cave >= 16 && sk) { cave_sky_frames++; if (sk > cave_sky_max) cave_sky_max = sk; if (cave_sky_first < 0) cave_sky_first = f; if (dir && cave_sky_frames <= 4) ppm(dir, sc, f, fb, "cavesky"); }
        }
        if (f >= 30 && getenv("CHUNK_CAVE") && getenv("CHUNK_FARLOG")) printf("f%d cave %d y %.1f farhits %u\n", f, mood.cave, (double)P.y, (unsigned)render_far_hits);
        if (f >= 30 && getenv("CHUNK_CAVE") && render_far_cave_lit) { cave_lit_frames++; if (render_far_cave_lit > cave_lit_max) cave_lit_max = render_far_cave_lit; if (cave_lit_first < 0) cave_lit_first = f; if (dir && cave_lit_frames <= 4) ppm(dir, sc, f, fb, "cavelit"); }
        if (f >= 30 && render_stray_ends) { stray_frames++; if (render_stray_ends > stray_max) stray_max = render_stray_ends; if (stray_first < 0) stray_first = f; }
        if (f >= 30) { if (render_edge_ends) edge_frames++; if (render_edge_ends > edge_max) { edge_max = render_edge_ends; edge_at = f; if (dir) ppm(dir, sc, 0, fb, "edgemax"); } }
        if (f >= 30) {
            sum += un; if (un > worst) worst = un; if (un2 > worst_all) worst_all = un2;
            if (un) { bad++; if (first < 0) first = f; last = f; run++; if (run > longest) longest = run; if (!prevhole) rows_late++; } else run = 0;
            prevhole = un > 0;
        }
        if (raw) fwrite(fb, 2, SCREEN_W * SCREEN_H, raw);
        int diff = 0;
        if (ref && fread(fb2, 2, SCREEN_W * SCREEN_H, ref) == SCREEN_W * SCREEN_H && f >= 30) {   /* the same walk in a larger window: a pixel that differs is where this window was too small */
            for (int i = 0; i < SCREEN_W * SCREEN_H; i++) if (fb[i] != fb2[i]) diff++;
            if (diff) { refd++; if (diff > refmax) { refmax = diff; refat = f; } if (dir && refd <= 8) { ppm(dir, sc, f, fb, "small"); ppm(dir, sc, f, fb2, "big"); } }
        }
        if (truth && f >= 30) {
            /* the finished window: the same camera and world, every row made (the next frames go on from there: a row early) */
            game_plan(&d);
            world_stream_flush();
            game_render_full(fb2);
            for (int i = 0; i < SCREEN_W * SCREEN_H; i++) if (fb[i] != fb2[i]) diff++;
            if (diff) badpx++;
        }
        if (dir && ((getenv("CHUNK_STRAY") && render_stray_ends > (unsigned)atoi(getenv("CHUNK_STRAY")) && f % 5 == 0) || (getenv("CHUNK_AT") && f == atoi(getenv("CHUNK_AT"))) || (un && shown < 8) || f % (getenv("CHUNK_EVERY") ? atoi(getenv("CHUNK_EVERY")) : 60) == 0 || (diff && shown < 8))) { if (un || diff) shown++; ppm(dir, sc, f, fb, un || diff ? "hole" : "f"); if (diff) ppm(dir, sc, f, fb2, "done"); }
    }
#if LK_FAR
    /* the far view: rays that leave the made window over land must end on its ground, not in sky (some frames of every scene do), and the grid is full */
    int far_bad = faroff || getenv("CHUNK_CAVE") ? 0 : (!far_hit_frames || far_empty() != 0);
    if (far_bad) printf("far view: no ray ended on its ground, or cells still empty (%d)\n", far_empty());
#else
    int far_bad = 0;
#endif
    int ok = !bad && !badpx && !stray_frames && !far_bad && !sky_frames && !cave_sky_frames && !cave_lit_frames;
    printf("chunk %s: %d frames, %d (frames from 30) with a column inside %d blocks not made (first %d, last %d, longest run %d frames, %d separate), worst %d columns, mean %.1f; "
           "anywhere in the window worst %d", sc, frames, bad, LK_MAX_DIST, first, last, longest, rows_late, worst, (double)sum / (frames > 30 ? frames - 30 : 1), worst_all);
    printf("; rays that ended at the window edge before the view distance: %d frames, most %u a frame (frame %d); rays that ended short NOT at the window edge (the ring seam): %d frames, most %u a frame, first at frame %d", edge_frames, (unsigned)edge_max, edge_at, stray_frames, (unsigned)stray_max, stray_first);
    printf("; far view: %d of %d frames end rays on its ground, a frame %lu rays on (%lu ended on ground, %lu cells stepped)", far_hit_frames, far_fr, far_fr ? far_calls / (unsigned long)far_fr : 0, far_fr ? far_hits / (unsigned long)far_fr : 0, far_fr ? far_steps / (unsigned long)far_fr : 0);
    printf("; hard ground/sky edges (ground ends under sky that must have met ground before the fog is whole): %d frames (%d columns, first %d at fog end %d)", sky_frames, sky_cols, sky_first, sky_fog);
    if (getenv("CHUNK_CAVE")) printf("; sky rays in a whole cave (mood.cave 16): %d frames, most %d rays (first %d)", cave_sky_frames, cave_sky_max, cave_sky_first);
    if (getenv("CHUNK_CAVE")) printf("; far ground lit from under rock: %d frames, most %u rays (first %d)", cave_lit_frames, (unsigned)cave_lit_max, cave_lit_first);
    if (truth) printf("; frames that differ from the finished window: %d", badpx);
    if (ref) printf("; against the larger window: %d frames differ, most %d pixels (frame %d)", refd, refmax, refat);
    printf("\n");
    printf("%s\n", ok ? "(PASS)" : "<-- FAIL");
    return ok ? 0 : 1;
}
