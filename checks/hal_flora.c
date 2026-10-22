/*
 * hal_flora.c - wild plants whose form comes from their place, not a fixed set (world.h plant_form, climate.c
 * cover_column, render_tex.c plant_pics; ALIVE.md step 8), in the game itself.
 *
 *   rule     the form by its place, as the life-form spectra have it (Raunkiaer; Midolo et al. 2024 over Europe's plots):
 *            reeds where water is within 3 blocks, ferns in a wood's shade (grass in a dry one); on cold ground cushions
 *            are most (chamaephytes lead the arctic and alpine floras: 6 patches in 8 here); on the plains grass and
 *            flowering herbs (hemicryptophytes: the temperate floras' half) about half and half; dry ground cacti and
 *            bunch grass with few herbs; desert sand a cactus on 1 spot in 4, the rest the rain's annuals
 *   world    every form comes up in the four zones' lands of a world (each 40 plants or more over the windows)
 *   density  each perennial form's plants on its own open ground match the model (form_cover by the rain, times the cell's
 *            plants as a share, less the grazed bare): observed / expected 0.85 to 1.15; grazed to half its plants a land has about half the grass
 *   flowers  the lands' flowering plants at midsummer (what the butterflies come to) as many as with flowers alone,
 *            0.8 to 1.25: the herbs flower the thicker in the room the grass leaves them
 *   pictures each form's picture differs from every other's (cut-out and colour); a herb flowers in summer, goes to seed
 *            in autumn, stands bare in winter; grass is greener in spring than in winter
 *   picked   picking a wild plant logs TK_PLANT with its form; tall grass gives a seed now and then, a reed nothing
 *
 * usage: build/flora [dir]   (with a dir: forms.ppm, each form's picture by season, and view_<form>.ppm in the world;
 *        exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"
#include "../games/lightkeep/render_int.h"

static int checks, fails;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
static uint16_t lcd[SCREEN_W * SCREEN_H];
static const char *dir;
void hal_present_rect(const uint16_t *fb, rect_t r) { for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2); }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char *const form_name[PF_N] = {"herb", "mushroom", "grass", "reed", "fern", "cushion", "cactus"};

static void ppm(const char *name, const uint16_t *px, int w, int h)
{
    if (!dir) return;
    mkdir(dir, 0755);
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int j = 0; j < w * h; j++) {
        uint16_t q = px[j];
        unsigned char rgb[3] = {(unsigned char)((q >> 11) * 255 / 31), (unsigned char)((q >> 5 & 63) * 255 / 63), (unsigned char)((q & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void press(uint16_t held) { input_t in = {0}; in.held = held; P.hp = 20; P.food = 20; runner_sim(in); }
static void aim_at(float x, float y, float z)
{
    float dx = x - P.x, dz = z - P.z, dy = y - (P.y + 1.6f + P.bob_y);
    P.yaw = atan2f(dz, dx);
    P.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
}
static int ground_y(int x, int z)                           /* a stander's ground: under a tree's crown, not on it */
{
    for (int k = colh_at(x, z) - 1; k > 0; k--) { int b = get(x, k, z); if (b != LEAVES && b != AIR && !(bflag[b] & F_CROSS)) return k + 1; }
    return 1;
}
static void stand(int x, int z) { P.x = (float)x + 0.5f; P.z = (float)z + 0.5f; P.y = (float)ground_y(x, z); P.vx = P.vy = P.vz = 0; }

/* ---------- a window's plants ---------- */
static int seen[PF_N], at_x[PF_N], at_y[PF_N], at_z[PF_N], at_n[PF_N];
static int win_x[64], win_z[64], win_zone[64];             /* the lands surveyed: a window's middle, its zone */
static double obs[PF_N], expct[PF_N];                       /* perennial forms on their own open ground: plants, the model's */
static void survey(void)
{
    for (int x = ox + 2; x < ox + WIN - 2; x++) for (int z = oz + 2; z < oz + WIN - 2; z++) {
        for (int y = WH - 1; y > 1; y--) {                  /* each wild plant on the ground */
            int b = get(x, y, z), g = get(x, y - 1, z);
            if (b < FLOWER_R || b > FLOWER_W || (g != GRASS && g != DIRT && g != SAND)) continue;
            int pf = plant_form(b, x, y, z);
            seen[pf]++;
            if (at_n[pf]++ % 37 == 5 || !at_x[pf]) {         /* (one to look at: not the first, so not always the edge's) */
                bool open = true;
                for (int d = 1; d <= 3 && open; d++) open = get(x + d, y, z) == AIR && get(x + d, y + 1, z) == AIR && get(x + d, y - 1, z) != AIR && get(x + d, y - 1, z) != WATER;
                if (open && (pf == PF_FERN || colh_at(x, z) <= y)) { at_x[pf] = x; at_y[pf] = y; at_z[pf] = z; }
            }
        }
        int h = WH - 1;                                     /* open ground: nothing over it but a plant */
        while (h > 0 && (get(x, h, z) == AIR || (h == colh_at(x, z) && get(x, h, z) >= FLOWER_R && get(x, h, z) <= FLOWER_W))) h--;
        int top = get(x, h, z), up = get(x, h + 1, z);
        if ((top != GRASS && top != DIRT && top != SAND) || h <= SEA || edit_find(x, h, z) || edit_find(x, h + 1, z)) continue;
        if (top == SAND && h <= SEA + 1) continue;
        if (fire_since(x, z) >= 0) continue;                /* (a new world: no town has tended any land yet) */
        int p = eco_plants(x, z), lk = plant_class(x, h + 1, z);
        if (top != SAND && scrub_at(x, z, p)) continue;
        int pf = plant_form_of(col_look(x, z), lk, col_wet(x, z), false, top == SAND, x, z);
        if (pf == PF_FORB || pf == PF_MUSH) continue;
        clim_t k = climate_at(x, z);
        int me = k.m + 24 * climate_wetyear() / 256, q = top == SAND ? form_cover(pf, me, lk) : form_cover(pf, me, lk) * plants_share(p) / 128;
        double bare = top != SAND && p < 96 ? (double)((96 - p) / 3) / 128 : 0;
        bool plant = up >= FLOWER_R && up <= FLOWER_W;
        expct[pf] += (1 - bare) * q / 128.0; obs[pf] += plant;
    }
}

/* a form's picture as drawn (render.c shade: its block and face), its cut-out */
static uint16_t pic(int pf, int b, int v, int u) { return tex8(form_own[pf] ? b : SAPLING, form_face[pf], v, u); }
static bool solid(int pf, int v, int u) { return cutm[CM_FORM + pf][v] >> u & 1; }
static void mean_rgb(int pf, int b, int *r, int *g, int *bl)
{
    int n = 0; *r = *g = *bl = 0;
    for (int v = 0; v < 8; v++) for (int u = 0; u < 8; u++) if (solid(pf, v, u)) {
        uint16_t q = pic(pf, b, v, u);
        *r += (q >> 11) * 255 / 31; *g += (q >> 5 & 63) * 255 / 63; *bl += (q & 31) * 255 / 31; n++;
    }
    if (n) { *r /= n; *g /= n; *bl /= n; }
}

static int inv_all(void) { int n = 0; for (int i = 0; i < INV_N; i++) n += P.inv[i].n; return n; }
static bool flower(int b) { return b >= FLOWER_R && b <= FLOWER_W; }
static uint32_t trail_at(void) { trail_flush(); trail_hdr_t h = {0}; svc_blob_read(TRAIL_BLOB, 0, &h, sizeof h); return h.next; }
static int plant_events(uint32_t from, int pf)
{
    int n = 0;
    for (uint32_t i = from, to = trail_at(); i < to; i++) {
        trail_ev_t e = {0};
        svc_blob_read(TRAIL_BLOB, sizeof(trail_hdr_t) + (size_t)(i % TRAIL_CAP) * sizeof e, &e, sizeof e);
        n += e.kind == TK_PLANT && (e.arg & 7) == pf;
    }
    return n;
}
static bool pick_at(int x, int y, int z)                       /* stand by it, aim and pick it */
{
    int b = get(x, y, z);
    stand(x + 2, z);
    for (int i = 0; i < 80 && get(x, y, z) == b; i++) { aim_at((float)x + 0.5f, (float)y + 0.35f, (float)z + 0.5f); press(BTN_R); }
    press(0); press(0);
    return get(x, y, z) != b;
}

int main(int argc, char **argv)
{
    dir = argc > 1 ? argv[1] : NULL;
    runner_init();

    /* ---------- the rule, by condition ---------- */
    {
        int n[4][PF_N] = {{0}};                             /* by look: as made, dry, cold, lush; open, not by water */
        for (int x = 0; x < 256; x++) for (int z = 0; z < 256; z++)
            for (int l = 0; l < 4; l++) n[l][plant_form_of(0, l, 0, false, false, x, z)]++;
        int all = 256 * 256, sand[PF_N] = {0};
        for (int x = 0; x < 256; x++) for (int z = 0; z < 256; z++) sand[plant_form_of(0, LOOK_DRY, 0, false, true, x, z)]++;
        printf("rule (of %d spots): plains grass %d herb %d; dry cactus %d grass %d herb %d; cold cushion %d grass %d; lush grass %d herb %d; desert sand cactus %d herb %d\n",
               all, n[0][PF_GRASS], n[0][PF_FORB], n[LOOK_DRY][PF_SUCC], n[LOOK_DRY][PF_GRASS], n[LOOK_DRY][PF_FORB], n[LOOK_COLD][PF_CUSHION], n[LOOK_COLD][PF_GRASS],
               n[LOOK_LUSH][PF_GRASS], n[LOOK_LUSH][PF_FORB], sand[PF_SUCC], sand[PF_FORB]);
        CHECK(n[0][PF_GRASS] * 10 >= all * 4 && n[0][PF_GRASS] * 10 <= all * 6, "plains: grass and herbs about half and half (%d grass of %d)", n[0][PF_GRASS], all);
        CHECK(n[LOOK_COLD][PF_CUSHION] * 10 >= all * 6, "cold: cushions most (%d of %d)", n[LOOK_COLD][PF_CUSHION], all);
        CHECK(n[LOOK_DRY][PF_FORB] * 5 <= all && n[LOOK_DRY][PF_SUCC] * 4 >= all, "dry: cacti a quarter or more, herbs a fifth or less (%d, %d of %d)", n[LOOK_DRY][PF_SUCC], n[LOOK_DRY][PF_FORB], all);
        CHECK(n[LOOK_LUSH][PF_GRASS] > n[LOOK_LUSH][PF_FORB], "wet meadow: grass leads (%d, %d)", n[LOOK_LUSH][PF_GRASS], n[LOOK_LUSH][PF_FORB]);
        CHECK(sand[PF_SUCC] * 5 >= all && sand[PF_SUCC] * 3 <= all, "desert sand: a cactus on 1 spot in 5 to 3 (%d of %d)", sand[PF_SUCC], all);
        bool reed = true, fern = true, mush = true;
        for (int l = 0; l < 16; l++) for (int s = 0; s < 2; s++) {
            int a = plant_form_of(l, l & 3, 3, s, false, 1, 2), f = plant_form_of(l & 3, l & 3, 1, true, false, 3, 4);
            reed &= (l & LOOK_DEAD) ? a == PF_MUSH : a == PF_REED;
            if (!(l & LOOK_DEAD)) fern &= (l & 3) == LOOK_DRY ? f == PF_GRASS : f == PF_FERN;
            mush &= !(l & LOOK_DEAD) || plant_form_of(l, l & 3, s, s, s, 5, 6) == PF_MUSH;
        }
        CHECK(reed && fern && mush, "reeds by water, ferns in a wood's shade (grass in a dry one), mushrooms on the rot (%d %d %d)", reed, fern, mush);
    }

    /* ---------- a world's lands ---------- */
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;
    M.start = 1 + SUMMER; M.day = 4;
    toast_clear();
    int x0 = ffloor(P.x), z0 = ffloor(P.z), lands = 0;
    for (int zone = 0; zone < 4; zone++) {
        int got = 0;
        for (int r = 0; r < 4000 && got < 6; r += 40)
            for (int a = 0; a < 32 && got < 6; a++) {
                int x = x0 + (int)(r * cosf(a * 0.19635f + zone)), z = z0 + (int)(r * sinf(a * 0.19635f + zone));
                if (climate_zone(x, z) != zone || height_at(x, z) <= SEA + 1) continue;
                world_load((float)x + 0.5f, (float)z + 0.5f);
                stand(x, z); press(0);
                win_x[lands] = x; win_z[lands] = z; win_zone[lands] = zone;
                survey(); got++; lands++;
                r += 120;                                   /* (the next well away) */
            }
    }
    printf("%d windows; plants:", lands);
    for (int pf = 0; pf < PF_N; pf++) printf(" %s %d", form_name[pf], seen[pf]);
    printf("\n");
    bool every = true;
    for (int pf = 0; pf < PF_N; pf++) every &= seen[pf] >= 40;
    CHECK(lands >= 16 && every, "every form comes up in the world (40 or more each over %d windows)", lands);
    for (int pf = PF_GRASS; pf < PF_N; pf++) {
        if (pf == PF_FERN) continue;                        /* (in the shade: build/plants counts its ground) */
        double r = expct[pf] > 0 ? obs[pf] / expct[pf] : 0;
        printf("density %-8s %5.0f plants, the model %7.1f: %.2f\n", form_name[pf], obs[pf], expct[pf], r);
        CHECK(expct[pf] >= 40 && r >= 0.85 && r <= 1.15, "%s: plants as the model has them (%.0f of %.1f)", form_name[pf], obs[pf], expct[pf]);
    }
    /* flowers: the forms take ground from the flowers, and the herbs flower the thicker where they stand, so the lands'
       flowering plants (what the butterflies come to, small.c) stay as many as with flowers alone, at midsummer */
    {
        int keep = M.day;
        M.day = SEASON_D + SEASON_D / 2;
        double fl[2][4] = {{0}};
        for (int pass = 0; pass < 2; pass++) {
            forms_grow = pass == 0;
            for (int w = 0; w < lands; w++) {
                world_load((float)win_x[w] + 4000.5f, (float)win_z[w] + 0.5f);   /* (away and back: made again) */
                world_load((float)win_x[w] + 0.5f, (float)win_z[w] + 0.5f);
                for (int x = ox; x < ox + WIN; x++) for (int z = oz; z < oz + WIN; z++) {
                    int y = colh_at(x, z), b = y < WH ? get(x, y, z) : AIR;
                    fl[pass][win_zone[w]] += flower(b) && (pass ? plant_form(b, x, y, z) != PF_MUSH : form_flowers(plant_form(b, x, y, z)));   /* (alone: every flower) */
                }
            }
        }
        forms_grow = true;
        M.day = keep;
        for (int w = 0; w < lands; w++) { world_load((float)win_x[w] + 4000.5f, (float)win_z[w] + 0.5f); break; }
        printf("flowering plants at midsummer, with the forms against flowers alone: plain %.0f/%.0f desert %.0f/%.0f cold %.0f/%.0f wet %.0f/%.0f\n",
               fl[0][Z_PLAIN], fl[1][Z_PLAIN], fl[0][Z_DESERT], fl[1][Z_DESERT], fl[0][Z_COLD], fl[1][Z_COLD], fl[0][Z_WET], fl[1][Z_WET]);
        double a = 0, b = 0;
        for (int z = 0; z < 4; z++) a += fl[0][z], b += fl[1][z];
        CHECK(b > 0 && a / b >= 0.8 && a / b <= 1.25, "the lands' flowering plants as many as with flowers alone (%.0f, %.0f): fewer on the dry plains' edge, more where the cold's cushions flower", a, b);
    }
    /* grazed: the start's cells grazed to half their plants, its window's grass columns as generated again */
    {
        world_load((float)x0 + 0.5f, (float)z0 + 0.5f);
        stand(x0, z0); press(0);
        double n[2] = {0}, cols[2] = {0}, want = 0, wn = 0;
        static uint8_t col[WH];
        for (int pass = 0; pass < 2; pass++) {
            if (pass) { int cx = x0 >> 5, cz = z0 >> 5; for (int i = -1; i <= 1; i++) for (int j = -1; j <= 1; j++) eco_poke((cx + i) * ECO_C + 16, (cz + j) * ECO_C + 16, -16, -1); }
            for (int x = (x0 >> 5) * 32 - 32; x < (x0 >> 5) * 32 + 64; x++) for (int z = (z0 >> 5) * 32 - 32; z < (z0 >> 5) * 32 + 64; z++) {
                if (!in_window(x, z) || edit_find(x, colh_at(x, z) - 1, z)) continue;
                gen_column(x, z, col);
                int h = WH - 2;
                while (h > 0 && (cell_id(col[h]) == AIR || flower(cell_id(col[h])))) h--;
                int top = cell_id(col[h]), up = cell_id(col[h + 1]);
                if ((top != GRASS && top != DIRT) || h <= SEA || up == LEAVES || up == SAPLING) continue;
                bool covered = false;
                for (int y = h + 2; y < WH && !covered; y++) covered = cell_id(col[y]) != AIR;
                if (covered || plant_form_of(gen_look, plant_class(x, h + 1, z), gen_wet, false, false, x, z) != PF_GRASS) continue;
                cols[pass]++; n[pass] += flower(up);
                if (pass) { int p = eco_plants(x, z); want += (1 - (p < 96 ? (double)((96 - p) / 3) / 128 : 0)) * plants_share(p) / 128; wn++; }
            }
        }
        double r = n[1] / cols[1] / (n[0] / cols[0] + 1e-9), m = want / (wn + 1e-9);
        printf("grazed to half the plants: grass %.3f a column of %.0f, as it was %.3f of %.0f: %.2f, the model %.2f\n", n[1] / cols[1], cols[1], n[0] / cols[0], cols[0], r, m);
        CHECK(cols[0] >= 300 && m > 0.3 && m < 0.5 && r >= m - 0.12 && r <= m + 0.12, "grazed land grows less grass, as the model has it (%.2f, %.2f)", r, m);
    }

    /* ---------- the pictures ---------- */
    render_season(SUMMER);
    {
        int same = 0, rgb[PF_N][3];
        for (int pf = 0; pf < PF_N; pf++) mean_rgb(pf, FLOWER_R, &rgb[pf][0], &rgb[pf][1], &rgb[pf][2]);
        for (int a = 0; a < PF_N; a++) for (int b = a + 1; b < PF_N; b++) {
            int dm = 0;
            for (int v = 0; v < 8; v++) dm += __builtin_popcount(cutm[CM_FORM + a][v] ^ cutm[CM_FORM + b][v]);
            int dc = abs(rgb[a][0] - rgb[b][0]) + abs(rgb[a][1] - rgb[b][1]) + abs(rgb[a][2] - rgb[b][2]);
            if (dm < 10 && dc < 30) { same++; printf("  %s and %s alike: %d texels, colour %d apart\n", form_name[a], form_name[b], dm, dc); }
        }
        CHECK(same == 0, "each form's picture differs from every other's (10 texels or a colour 30 apart)");
    }
    static uint16_t sheet[4 * 104 * PF_N * 104];             /* forms across, seasons down, 12x each, a red, then a blue flower's */
    int sw = PF_N * 104, red[4] = {0}, cut[4] = {0}, ggreen[4] = {0};
    for (int s = 0; s < 4; s++) {
        render_season(s);
        for (int pf = 0; pf < PF_N; pf++) {
            int b = pf == PF_CUSHION || pf == PF_SUCC ? FLOWER_B : FLOWER_R;
            for (int y = 0; y < 104; y++) for (int x = 0; x < 104; x++) {
                int v = 7 - (y - 4) / 12, u = (x - 4) / 12;
                bool in = y >= 4 && y < 100 && x >= 4 && x < 100 && solid(pf, v, u);
                sheet[(s * 104 + y) * sw + pf * 104 + x] = in ? pic(pf, b, v, u) : RGB565(150, 190, 225);
            }
        }
        for (int v = 0; v < 8; v++) for (int u = 0; u < 8; u++) if (solid(PF_FORB, v, u)) {
            uint16_t q = pic(PF_FORB, FLOWER_R, v, u); cut[s]++;
            red[s] += (q >> 11) * 255 / 31 > 180 && (q >> 5 & 63) * 255 / 63 < 90;
        }
        int r, g, bl; mean_rgb(PF_GRASS, FLOWER_R, &r, &g, &bl); ggreen[s] = g - r;
    }
    ppm("forms", sheet, sw, 4 * 104);
    printf("herb: red texels spring %d summer %d autumn %d winter %d; texels %d %d %d %d; grass green over red: %d %d %d %d\n",
           red[0], red[1], red[2], red[3], cut[0], cut[1], cut[2], cut[3], ggreen[0], ggreen[1], ggreen[2], ggreen[3]);
    CHECK(red[SUMMER] >= 6 && red[AUTUMN] == 0 && red[WINTER] == 0 && cut[WINTER] < cut[SUMMER], "a herb flowers in summer, seeds in autumn, bare in winter");
    CHECK(ggreen[SPRING] > ggreen[WINTER] + 30, "grass is greener in spring than in winter");
    render_season(SUMMER);

    /* ---------- each in the world, and picked ---------- */
    int picked = 0, logged = 0, seeds = 0, reed_gain = -1, grass_n = 0;
    for (int pf = 0; pf < PF_N; pf++) {
        if (!at_x[pf]) continue;
        int x = at_x[pf], y = at_y[pf], z = at_z[pf];
        world_load((float)x + 0.5f, (float)z + 0.5f);
        stand(x + 3, z);
        for (int i = 0; i < 120; i++) { stand(x + 3, z); aim_at((float)x + 0.5f, (float)y + 0.4f, (float)z + 0.5f); press(0); }   /* (the region sign fades) */
        P.pitch -= 0.15f;
        toast_clear(); game_render_full(lcd);
        char nm[32]; snprintf(nm, sizeof nm, "view_%s", form_name[pf]); ppm(nm, lcd, SCREEN_W, SCREEN_H);
        if (pf == PF_MUSH || get(x, y, z) < FLOWER_R || get(x, y, z) > FLOWER_W) continue;
        uint32_t t0 = trail_at();
        int s0 = inv_count(I_SEEDS), items0 = inv_all();
        if (!pick_at(x, y, z)) continue;
        picked++; logged += plant_events(t0, pf) == 1;
        int items1 = inv_all();
        if (pf == PF_REED) reed_gain = items1 - items0;
        if (pf == PF_GRASS) {                               /* and 29 more where it grows */
            seeds += inv_count(I_SEEDS) - s0; grass_n++;
            for (int k = 0; k < 29; k++) {
                int s1 = inv_count(I_SEEDS);
                set_block(x, y, z, FLOWER_R);
                if (plant_form(FLOWER_R, x, y, z) != PF_GRASS || !pick_at(x, y, z)) break;
                seeds += inv_count(I_SEEDS) - s1; grass_n++;
            }
        }
    }
    printf("picked %d forms, %d logged with their form; grass %d picked, %d seeds; a reed gave %d\n", picked, logged, grass_n, seeds, reed_gain);
    CHECK(picked >= 5 && logged == picked, "picking a wild plant logs its form (%d of %d)", logged, picked);
    CHECK(grass_n == 30 && seeds >= 4 && seeds <= 18, "tall grass gives a seed now and then (%d of %d)", seeds, grass_n);
    CHECK(reed_gain == 0, "a reed gives nothing (%d)", reed_gain);

    printf("flora: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
