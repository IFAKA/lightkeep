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
 *   shapes   each plant drawn from its place (climate.c plant_shape, render_tex.c form_px), over every plant the lands'
 *            windows met: taller where wetter (Moles et al. 2009: grass and herbs, r 0.3 or more with the rain), a herb's
 *            leaves longer where wetter and warmer (Wright et al. 2017), a cactus thicker where drier and armed only when
 *            thin (Felger and Lowe 1967), a herb's flower bigger the bigger the herb (Corner's rules), grass a texel lower
 *            at 22 over the sea than at 4 (Korner 2003), a fern's fronds reaching further in shade or wet (Poorter et al.
 *            2009), grazed grass as short as the model has it and its seed heads eaten (Diaz et al. 2007); every picture
 *            grows from the ground with nothing floating, each form in a dozen pictures or more, and no more than a tenth
 *            of the pairs of lands with their plants' mean pictures within 1.5 texels
 *   colours  each plant's leaves from its place (climate.c leaf_tone, render_tex.c plant_tones), over the summer's plants:
 *            dry land's bluer and greyer than wet land's (blue/green 0.08 more, saturation 0.06 less: a waxy bloom, Agrawal
 *            et al. 2009), the shade's darker (0.88 or less: Lichtenthaler et al. 2007), the cold's and the heights' redder
 *            (red/green 0.08 more: Chalker-Scott 1999), a dry land's grass straw in summer (Volaire and Norton 2006), poor
 *            soil's yellow-green on 2 plants in 100 or more and most leaves as made; 8 lands in 10 show 3 colours or more
 *            (leaf tones and petals, each 5% of the plants) while no more than a quarter of the pairs of lands have their
 *            mean leaf within 6; petals (climate.c petal_shares): the plains' as the world's floras (Weevers 1952), more
 *            blue where the bumblebees lead, white and yellow 70% on the coldest ground (Arnold et al. 2009), less white
 *            in the dry (Dalrymple et al. 2020), more white and red in the warm wet; each zone's flowers within 8 of 100
 *            of the model for its places; every season's tones fit the palette (TEX_PAL)
 *   picked   picking a wild plant logs TK_PLANT with its form and TK_HUE with its leaves' tone and petals; tall grass gives a seed now and then, a reed nothing
 *
 * usage: build/flora [dir]   (with a dir: forms.ppm, each form's picture by season, lands.ppm, each land's plants (a
 *        row a land, three of each form, in their colours), view_<form>.ppm in the world, and meadow_<form>_<season>.ppm
 *        round each form's spot in summer and autumn;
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
#include "lightkeep.h"
#include "render_int.h"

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
static double obs[PF_N], expct[PF_N];
static double pet_obs[4][4], pet_exp[4][4];                 /* flowering plants by zone and petal colour: met, the model's (climate.c petal_shares) */                       /* perennial forms on their own open ground: plants, the model's */
typedef struct { uint8_t pf, w, b, wet; int16_t m, t, alt, shade; uint32_t sh; } smp_t;   /* a plant met: its shape and place */
#define NS 60000
static smp_t smp[NS];
static int ns, cur_w;
static void survey(void)
{
    for (int x = ox + 2; x < ox + WIN - 2; x++) for (int z = oz + 2; z < oz + WIN - 2; z++) {
        for (int y = WH - 1; y > 1; y--) {                  /* each wild plant on the ground */
            int b = get(x, y, z), g = get(x, y - 1, z);
            if (b < FLOWER_R || b > FLOWER_W || (g != GRASS && g != DIRT && g != SAND)) continue;
            int pf = plant_form(b, x, y, z);
            seen[pf]++;
            if (ns < NS) {
                clim_t k = climate_at(x, z);
                smp[ns++] = (smp_t){(uint8_t)pf, (uint8_t)cur_w, (uint8_t)b, (uint8_t)col_wet(x, z), (int16_t)k.m, (int16_t)k.t, (int16_t)(y - SEA),
                                    (int16_t)(colh_at(x, z) > y ? colh_at(x, z) - y : 0), plant_shape(pf, x, y, z)};
            }
            if (form_flowers(pf)) {
                int sh4[4];
                place_petals(x, z, y - SEA, sh4);
                pet_obs[win_zone[cur_w]][b - FLOWER_R]++;
                for (int c = 0; c < 4; c++) pet_exp[win_zone[cur_w]][c] += sh4[c] / 256.0;
            }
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

/* a form's picture as drawn (render.c cross_hit and shade): a wild one's by form_px of its shape, its part's column on
   its block's face, a grain of 8 down it; a mushroom's its cut-out */
static int part(int pf, uint32_t sh, int v, int u) { return pf == PF_MUSH ? (cutm[CM_FORM + PF_MUSH][v] >> u & 1 ? 0 : -1) : form_px(pf, sh, u, v); }
static bool solid(int pf, uint32_t sh, int v, int u) { return part(pf, sh, v, u) >= 0; }
static uint16_t pic(int pf, uint32_t sh, int b, int v, int u)
{
    if (pf == PF_MUSH) return tex8(b, form_face[pf], v, u);
    int pt = part(pf, sh, v, u), tb = form_own[pf] ? b : SAPLING, po = plant_pal(pf, pt, ps_t(sh), &tb);   /* its leaves by its place */
    return tex_pal[po + tex[tb - 1][form_face[pf]][(u * 5 + v * 3 + ps_r(sh)) & 7][form_col0[pf] + pt]];
}
static bool leaf_rgb(int pf, uint32_t sh, int b, double c[3])   /* a plant's leaves' mean colour (its petals not) */
{
    int n = 0; c[0] = c[1] = c[2] = 0;
    for (int v = 0; v < 8; v++) for (int u = 0; u < 8; u++) {
        int pt = part(pf, sh, v, u);
        if (pt < 0 || (form_own[pf] && form_petal[pf] >> pt & 1)) continue;
        uint16_t q = pic(pf, sh, b, v, u);
        c[0] += (q >> 11) * 255 / 31; c[1] += (q >> 5 & 63) * 255 / 63; c[2] += (q & 31) * 255 / 31; n++;
    }
    if (n) for (int i = 0; i < 3; i++) c[i] /= n;
    return n > 0;
}
static void mean_rgb(int pf, uint32_t sh, int b, int *r, int *g, int *bl)
{
    int n = 0; *r = *g = *bl = 0;
    for (int v = 0; v < 8; v++) for (int u = 0; u < 8; u++) if (solid(pf, sh, v, u)) {
        uint16_t q = pic(pf, sh, b, v, u);
        *r += (q >> 11) * 255 / 31; *g += (q >> 5 & 63) * 255 / 63; *bl += (q & 31) * 255 / 31; n++;
    }
    if (n) { *r /= n; *g /= n; *bl /= n; }
}
static uint32_t typ(int pf)                                 /* a middling one (a herb tall enough for its full flower) */
{
    return pf == PF_FORB ? 7 | 2 << PS_W | 2 << PS_E : form_typical(pf);
}
static uint64_t mask_of(int pf, uint32_t sh)                /* its cut-out, bit v*8+u */
{
    uint64_t m = 0;
    for (int v = 0; v < 8; v++) for (int u = 0; u < 8; u++) if (solid(pf, sh, v, u)) m |= 1ull << (v * 8 + u);
    return m;
}
static int floating(uint64_t m)                             /* its texels not joined to the ground row (8 ways round) */
{
    uint64_t reach = m & 0xFF, prev = 0;
    while (reach != prev) {
        prev = reach;
        uint64_t s = reach | reach << 8 | reach >> 8;
        s |= (s << 1 & ~0x0101010101010101ull) | (s >> 1 & ~0x8080808080808080ull);
        reach = s & m;
    }
    return __builtin_popcountll(m & ~reach);
}
static double corr(const double *a, const double *b, int n)
{
    double ma = 0, mb = 0, sab = 0, saa = 0, sbb = 0;
    for (int i = 0; i < n; i++) ma += a[i], mb += b[i];
    ma /= n > 0 ? n : 1; mb /= n > 0 ? n : 1;
    for (int i = 0; i < n; i++) sab += (a[i] - ma) * (b[i] - mb), saa += (a[i] - ma) * (a[i] - ma), sbb += (b[i] - mb) * (b[i] - mb);
    return saa > 0 && sbb > 0 ? sab / sqrt(saa * sbb) : 0;
}
static void ptiles_away(void)                               /* the plant tiles all filled far off: made again when back */
{
    for (int i = 0; i < 7; i++) for (int j = 0; j < 7; j++) plant_class(100000 + i * 8, 0, 100000 + j * 8);
}

static int inv_all(void) { int n = 0; for (int i = 0; i < INV_N; i++) n += P.inv[i].n; return n; }
static bool flower(int b) { return b >= FLOWER_R && b <= FLOWER_W; }
static uint32_t trail_at(void) { trail_flush(); trail_hdr_t h = {0}; svc_blob_read(TRAIL_BLOB, 0, &h, sizeof h); return h.next; }
static int plant_events(uint32_t from, int pf, int hue)   /* TK_PLANT of its form, and TK_HUE of its colours (hue < 0: none) */
{
    int n = 0, h = hue < 0;
    for (uint32_t i = from, to = trail_at(); i < to; i++) {
        trail_ev_t e = {0};
        svc_blob_read(TRAIL_BLOB, sizeof(trail_hdr_t) + (size_t)(i % TRAIL_CAP) * sizeof e, &e, sizeof e);
        n += e.kind == TK_PLANT && (e.arg & 7) == pf;
        h += e.kind == TK_HUE && e.arg == hue;
    }
    return h == 1 ? n : -n;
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
    spawn_plain_only = true;                               /* this check pins a seed's old start: the plain one, with no tree asked (PLAN 19.8 step 9) */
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
                cur_w = lands; survey(); got++; lands++;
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
        double n[2] = {0}, cols[2] = {0}, want = 0, wn = 0, gh[2] = {0}, heads[2] = {0}, gf[2] = {0};
        static uint8_t col[WH];
        for (int pass = 0; pass < 2; pass++) {
            if (pass) { int cx = x0 >> 5, cz = z0 >> 5; for (int i = -1; i <= 1; i++) for (int j = -1; j <= 1; j++) eco_poke((cx + i) * ECO_C + 16, (cz + j) * ECO_C + 16, -16, -1); ptiles_away(); }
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
                uint32_t sh = plant_shape(PF_GRASS, x, h + 1, z);
                gh[pass] += ps_h(sh); heads[pass] += ps_e(sh) >> 1;
                int g = eco_plants((x >> 3) * 8 + 4, (z >> 3) * 8 + 4) >> 4;   /* the model's: height by the tile's plants */
                gf[pass] += g < 8 ? (8 + g) / 16.0 : g > 10 ? 1.08 : 1;
                if (pass) { int p = eco_plants(x, z); want += (1 - (p < 96 ? (double)((96 - p) / 3) / 128 : 0)) * plants_share(p) / 128; wn++; }
            }
        }
        double r = n[1] / cols[1] / (n[0] / cols[0] + 1e-9), m = want / (wn + 1e-9);
        printf("grazed to half the plants: grass %.3f a column of %.0f, as it was %.3f of %.0f: %.2f, the model %.2f\n", n[1] / cols[1], cols[1], n[0] / cols[0], cols[0], r, m);
        CHECK(cols[0] >= 300 && m > 0.3 && m < 0.5 && r >= m - 0.12 && r <= m + 0.12, "grazed land grows less grass, as the model has it (%.2f, %.2f)", r, m);
        double hr = gh[1] / cols[1] / (gh[0] / cols[0] + 1e-9), hm = gf[1] / cols[1] / (gf[0] / cols[0] + 1e-9), h0 = heads[0] / cols[0], h1 = heads[1] / cols[1];
        printf("grazed: grass height %.2f of what it was (%.2f, %.2f texels), the model %.2f; with seed heads %.2f, was %.2f\n", hr, gh[1] / cols[1], gh[0] / cols[0], hm, h1, h0);
        CHECK(hr < 0.9 && fabs(hr - hm) <= 0.12 && h1 < h0 * 0.5, "grazed grass is shorter, its seed heads eaten (Diaz et al. 2007): height %.2f (the model %.2f), heads %.2f of %.2f", hr, hm, h1, h0);
    }

    /* ---------- the pictures ---------- */
    render_season(SUMMER);
    {
        int same = 0, rgb[PF_N][3];
        for (int pf = 0; pf < PF_N; pf++) mean_rgb(pf, typ(pf), FLOWER_R, &rgb[pf][0], &rgb[pf][1], &rgb[pf][2]);
        for (int a = 0; a < PF_N; a++) for (int b = a + 1; b < PF_N; b++) {
            int dm = __builtin_popcountll(mask_of(a, typ(a)) ^ mask_of(b, typ(b)));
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
                bool in = y >= 4 && y < 100 && x >= 4 && x < 100 && solid(pf, typ(pf), v, u);
                sheet[(s * 104 + y) * sw + pf * 104 + x] = in ? pic(pf, typ(pf), b, v, u) : RGB565(150, 190, 225);
            }
        }
        for (int v = 0; v < 8; v++) for (int u = 0; u < 8; u++) if (solid(PF_FORB, typ(PF_FORB), v, u)) {
            uint16_t q = pic(PF_FORB, typ(PF_FORB), FLOWER_R, v, u); cut[s]++;
            red[s] += (q >> 11) * 255 / 31 > 180 && (q >> 5 & 63) * 255 / 63 < 90;
        }
        int r, g, bl; mean_rgb(PF_GRASS, typ(PF_GRASS), FLOWER_R, &r, &g, &bl); ggreen[s] = g - r;
    }
    ppm("forms", sheet, sw, 4 * 104);
    printf("herb: red texels spring %d summer %d autumn %d winter %d; texels %d %d %d %d; grass green over red: %d %d %d %d\n",
           red[0], red[1], red[2], red[3], cut[0], cut[1], cut[2], cut[3], ggreen[0], ggreen[1], ggreen[2], ggreen[3]);
    CHECK(red[SUMMER] >= 6 && red[AUTUMN] == 0 && red[WINTER] == 0 && cut[WINTER] < cut[SUMMER], "a herb flowers in summer, seeds in autumn, bare in winter");
    CHECK(ggreen[SPRING] > ggreen[WINTER] + 30, "grass is greener in spring than in winter");
    render_season(SUMMER);

    /* ---------- each plant's shape from its place (climate.c plant_shape), over the lands' plants met ---------- */
    {
        static double a[NS], c[NS];
        int n = 0;
        #define PAIRS(cond, X, Y) do { n = 0; for (int i = 0; i < ns; i++) { const smp_t *q = &smp[i]; if (cond) { a[n] = (X); c[n] = (Y); n++; } } } while (0)
        PAIRS(q->pf == PF_GRASS, q->m, ps_h(q->sh));
        double rg = corr(a, c, n); int ng = n;
        PAIRS(q->pf == PF_FORB, q->m, ps_h(q->sh));
        double rf = corr(a, c, n);
        PAIRS(q->pf == PF_FORB, q->m + q->t, ps_w(q->sh));
        double rl = corr(a, c, n);
        PAIRS(q->pf == PF_SUCC, q->m, ps_w(q->sh));
        double rc = corr(a, c, n); int nc = n;
        PAIRS(q->pf == PF_FORB, ps_h(q->sh), ps_e(q->sh));
        double re = corr(a, c, n);
        #undef PAIRS
        double hl[2] = {0}, nl[2] = {0};                    /* grass at 4 over the sea and at 22 (the cold's edge), else alike */
        for (int i = 0; i < 4000; i++) for (int k = 0; k < 2; k++) { hl[k] += ps_h(plant_shape(PF_GRASS, 50000 + i * 3, SEA + (k ? 22 : 4), 7)); nl[k]++; }
        double ra = hl[0] / nl[0] - hl[1] / nl[1];
        double fw[2] = {0}, fn[2] = {0};
        for (int i = 0; i < ns; i++) if (smp[i].pf == PF_FERN) { int k = smp[i].shade >= 4 || smp[i].wet >= 2; fw[k] += ps_w(smp[i].sh); fn[k]++; }
        int arms_thick = 0;
        for (int i = 0; i < ns; i++) arms_thick += smp[i].pf == PF_SUCC && ps_w(smp[i].sh) > 1 && ps_e(smp[i].sh);
        printf("traits: grass height by rain r %.2f (%d), herb height by rain r %.2f, herb leaves by rain and warmth r %.2f, cactus girth by rain r %.2f (%d),\n"
               "        herb flower by its height r %.2f, grass lower on the heights by %.2f; fern reach shaded or wet %.2f (%.0f), open and dry %.2f (%.0f)\n",
               rg, ng, rf, rl, rc, nc, re, ra, fw[1] / (fn[1] + 1e-9), fn[1], fw[0] / (fn[0] + 1e-9), fn[0]);
        CHECK(ng >= 200 && rg >= 0.3 && rf >= 0.3, "taller where wetter (Moles et al. 2009): grass r %.2f, herbs r %.2f", rg, rf);
        CHECK(rl >= 0.3, "a herb's leaves longer where wetter and warmer (Wright et al. 2017): r %.2f", rl);
        CHECK(nc >= 40 && rc <= -0.3 && arms_thick == 0, "a cactus thicker where drier, arms only on the thin (Felger and Lowe 1967): r %.2f, %d armed thick", rc, arms_thick);
        CHECK(re >= 0.6, "a herb's flower bigger the bigger the herb (Corner's rules): r %.2f", re);
        CHECK(ra >= 0.8, "shorter on the heights (Korner 2003): grass a texel or more lower (%.2f)", ra);
        CHECK(fn[0] >= 20 && fn[1] >= 20 && fw[1] / fn[1] >= fw[0] / fn[0] + 0.5, "a fern's fronds reach further in the shade and the wet (Poorter et al. 2009): %.2f, %.2f",
              fw[1] / (fn[1] + 1e-9), fw[0] / (fn[0] + 1e-9));

        /* every one reads as a plant: grows from the ground, nothing floating, neither a speck nor a block */
        static uint64_t mk[PF_N][NS / 4];
        int nm[PF_N] = {0}, bad = 0, lo[PF_N], hi[PF_N];
        for (int pf = 0; pf < PF_N; pf++) lo[pf] = 64, hi[pf] = 0;
        for (int i = 0; i < ns; i++) {
            int pf = smp[i].pf;
            uint64_t m = mask_of(pf, smp[i].sh);
            int t = __builtin_popcountll(m), fl = floating(m);
            if (t < lo[pf]) lo[pf] = t;
            if (t > hi[pf]) hi[pf] = t;
            if (!(m & 0xFF) || fl || t < 4 || t > 44) { if (bad++ < 8) printf("  %s %05x: %d texels, %d floating%s\n", form_name[pf], (unsigned)smp[i].sh, t, fl, m & 0xFF ? "" : ", off the ground");
                                                          for (int v = 7; v >= 0; v--) { printf("    "); for (int u = 0; u < 8; u++) putchar(m >> (v * 8 + u) & 1 ? '#' : '.'); printf("\n"); } }
            bool dup = false;
            uint64_t pk = 1469598103934665603ull;          /* the picture: its parts texel by texel (a flower is a picture's) */
            for (int t = 0; t < 64; t++) pk = (pk ^ (uint64_t)(part(pf, smp[i].sh, t >> 3, t & 7) + 1)) * 1099511628211ull;
            for (int j = 0; j < nm[pf] && !dup; j++) dup = mk[pf][j] == pk;
            if (!dup && nm[pf] < NS / 4) mk[pf][nm[pf]++] = pk;
        }
        printf("pictures (summer):");
        for (int pf = 0; pf < PF_N; pf++) printf(" %s %d (%d-%d texels)", form_name[pf], nm[pf], lo[pf], hi[pf]);
        printf("; %d not a plant\n", bad);
        CHECK(bad == 0, "every plant's picture grows from the ground, none floating, 4 to 44 texels (%d not)", bad);
        bool many = true;
        for (int pf = 0; pf < PF_N; pf++) many &= pf == PF_MUSH || nm[pf] >= 12;
        CHECK(many, "each wild form comes in a dozen pictures or more over the lands");

        /* no two lands' plants alike: each pair of lands with a form in common (10 or more each), their mean pictures */
        static float img[64][PF_N][64];
        static int cnt[64][PF_N];
        for (int i = 0; i < ns; i++) {
            uint64_t m = mask_of(smp[i].pf, smp[i].sh);
            cnt[smp[i].w][smp[i].pf]++;
            for (int t = 0; t < 64; t++) img[smp[i].w][smp[i].pf][t] += (float)(m >> t & 1);
        }
        int pairs = 0, alike = 0; float least = 1e9f;
        for (int w = 0; w < lands; w++) for (int pf = 0; pf < PF_N; pf++) if (cnt[w][pf]) for (int t = 0; t < 64; t++) img[w][pf][t] /= (float)cnt[w][pf];
        for (int a1 = 0; a1 < lands; a1++) for (int b1 = a1 + 1; b1 < lands; b1++) {
            float best = 0; int common = 0;
            for (int pf = 0; pf < PF_N; pf++) {
                if (pf == PF_MUSH || cnt[a1][pf] < 10 || cnt[b1][pf] < 10) continue;
                float d = 0;
                for (int t = 0; t < 64; t++) d += fabsf(img[a1][pf][t] - img[b1][pf][t]);
                if (d > best) best = d;
                common++;
            }
            if (!common) continue;
            pairs++; alike += best < 1.5f;
            if (best < least) least = best;
            if (best < 1.5f && alike <= 5) printf("  lands %d (zone %d) and %d (zone %d) alike: %.2f texels\n", a1, win_zone[a1], b1, win_zone[b1], best);
        }
        printf("lands: %d pairs with a form in common, %d alike (their plants' mean pictures within 1.5 texels), the nearest %.2f\n", pairs, alike, least);
        CHECK(pairs >= 50 && alike * 10 <= pairs, "lands' plants differ: a tenth of the pairs alike at most (%d of %d)", alike, pairs);

        if (dir) {                                          /* the sheet: each land down, its forms across, three of each */
            static uint16_t ls[64 * 36 * PF_N * 104];
            int lw = PF_N * 104, got[64][PF_N] = {{0}};
            for (int j = 0; j < lands * 36 * lw; j++) ls[j] = RGB565(150, 190, 225);
            for (int i = 0; i < ns; i++) {
                int w = smp[i].w, pf = smp[i].pf;
                if (got[w][pf] >= 3 || i % 3) continue;
                int k = got[w][pf]++;
                for (int v = 0; v < 8; v++) for (int u = 0; u < 8; u++) if (solid(pf, smp[i].sh, v, u))
                    for (int yy = 0; yy < 4; yy++) for (int xx = 0; xx < 4; xx++)
                        ls[(w * 36 + 2 + (7 - v) * 4 + yy) * lw + pf * 104 + 2 + k * 34 + u * 4 + xx] = pic(pf, smp[i].sh, smp[i].b, v, u);
            }
            ppm("lands", ls, lw, lands * 36);
        }
    }

    /* ---------- each plant's colours from its place (climate.c leaf_tone, petal_shares; render_tex.c plant_tones) ---------- */
    {
        /* leaves, over the summer's plants met: the place's dryness, warmth and cold as climate.c has them */
        double gm[6][4] = {{0}};                            /* sums of r, g, b, n: dry, wet (not grass); shaded, open; cold, warm */
        double st[2][4] = {{0}};                            /* grass: dry, wet */
        int tones[PT_N] = {0}, nl = 0;
        static double lc[64][4];                            /* each land's leaves' mean colour */
        static int lt[64][PT_N + 4], ln[64];               /* each land's tones and petals met */
        for (int i = 0; i < ns; i++) {
            const smp_t *q = &smp[i];
            double c[3];
            if (q->pf == PF_MUSH || !leaf_rgb(q->pf, q->sh, q->b, c)) continue;
            clim_t k = {q->t, q->m, 0};
            int d = place_dry(k), w = place_warm(k);
            int qw = (5 - w) * 3, qa = (q->alt - 14) * 15 / 24, cold = qw > qa ? qw : qa;
            int g[3] = {q->pf == PF_GRASS ? -1 : d >= 11 ? 0 : d <= 4 ? 1 : -1, q->shade >= 3 ? 2 : q->shade == 0 ? 3 : -1, cold >= 8 ? 4 : cold <= 0 ? 5 : -1};
            for (int k = 0; k < 3; k++) if (g[k] >= 0) { for (int j = 0; j < 3; j++) gm[g[k]][j] += c[j]; gm[g[k]][3]++; }
            if (q->pf == PF_GRASS && q->shade == 0 && (d >= 11 || d <= 4)) { int k = d <= 4; for (int j = 0; j < 3; j++) st[k][j] += c[j]; st[k][3]++; }
            tones[ps_t(q->sh)]++; nl++;
            for (int j = 0; j < 3; j++) lc[q->w][j] += c[j];
            lc[q->w][3]++; lt[q->w][ps_t(q->sh)]++; ln[q->w]++;
            if (form_flowers(q->pf)) lt[q->w][PT_N + q->b - FLOWER_R]++;
        }
        for (int k = 0; k < 6; k++) for (int j = 0; j < 3; j++) gm[k][j] /= gm[k][3] + 1e-9;
        for (int k = 0; k < 2; k++) for (int j = 0; j < 3; j++) st[k][j] /= st[k][3] + 1e-9;
        #define BG(k) (gm[k][2] / (gm[k][1] + 1e-9))
        #define SAT(k) ((fmax(gm[k][0], fmax(gm[k][1], gm[k][2])) - fmin(gm[k][0], fmin(gm[k][1], gm[k][2]))) / (fmax(gm[k][0], fmax(gm[k][1], gm[k][2])) + 1e-9))
        #define LUM(k) (0.3 * gm[k][0] + 0.59 * gm[k][1] + 0.11 * gm[k][2])
        #define RG(k) (gm[k][0] / (gm[k][1] + 1e-9))
        printf("leaves: tones base %d dry %d shade %d poor %d cold %d of %d\n", tones[PT_BASE], tones[PT_DRY], tones[PT_SHADE], tones[PT_POOR], tones[PT_COLD], nl);
        printf("leaves: dry (%.0f) blue/green %.2f grey %.2f, wet (%.0f) %.2f %.2f; shaded (%.0f) light %.0f, open (%.0f) %.0f; cold (%.0f) red/green %.2f, warm (%.0f) %.2f\n",
               gm[0][3], BG(0), SAT(0), gm[1][3], BG(1), SAT(1), gm[2][3], LUM(2), gm[3][3], LUM(3), gm[4][3], RG(4), gm[5][3], RG(5));
        printf("grass in summer: dry (%.0f) red/green %.2f, wet (%.0f) %.2f\n", st[0][3], st[0][0] / (st[0][1] + 1e-9), st[1][3], st[1][0] / (st[1][1] + 1e-9));
        CHECK(gm[0][3] >= 100 && gm[1][3] >= 100 && BG(0) >= BG(1) + 0.08 && SAT(0) <= SAT(1) - 0.06,
              "dry land's leaves bluer and greyer than wet land's (a waxy bloom: Agrawal et al. 2009): blue/green %.2f against %.2f, saturation %.2f against %.2f", BG(0), BG(1), SAT(0), SAT(1));
        CHECK(gm[2][3] >= 100 && gm[3][3] >= 100 && LUM(2) <= LUM(3) * 0.88,
              "leaves in the shade darker (more chlorophyll: Lichtenthaler et al. 2007): %.0f against %.0f", LUM(2), LUM(3));
        CHECK(gm[4][3] >= 100 && gm[5][3] >= 100 && RG(4) >= RG(5) + 0.08,
              "leaves redder in the cold and up high (anthocyanin: Chalker-Scott 1999): red/green %.2f against %.2f", RG(4), RG(5));
        CHECK(st[0][3] >= 50 && st[1][3] >= 50 && st[0][0] / st[0][1] >= st[1][0] / st[1][1] + 0.25,
              "a dry land's grass cured to straw in summer (Volaire and Norton 2006): red/green %.2f against %.2f", st[0][0] / st[0][1], st[1][0] / st[1][1]);
        CHECK(tones[PT_POOR] * 50 >= nl && tones[PT_BASE] * 100 >= nl * 40,
              "poor soil's yellow-green comes up (%d of %d) and most leaves stay as made (%d)", tones[PT_POOR], nl, tones[PT_BASE]);

        /* a meadow is not one colour, while lands still differ */
        int lands_n = 0, varied = 0, pairs = 0, alike = 0;
        for (int w = 0; w < lands; w++) {
            if (ln[w] < 40) continue;
            lands_n++;
            int kinds = 0;
            for (int k = 0; k < PT_N + 4; k++) kinds += lt[w][k] * 100 >= ln[w] * 5;   /* (petals of all the plants) */
            varied += kinds >= 3;
            for (int j = 0; j < 3; j++) lc[w][j] /= lc[w][3];
        }
        for (int a1 = 0; a1 < lands; a1++) for (int b1 = a1 + 1; b1 < lands; b1++) {
            if (ln[a1] < 40 || ln[b1] < 40) continue;
            pairs++; alike += fabs(lc[a1][0] - lc[b1][0]) + fabs(lc[a1][1] - lc[b1][1]) + fabs(lc[a1][2] - lc[b1][2]) < 6;
        }
        printf("lands: %d of %d with 3 colours or more (each 5%% of its plants: leaf tones and petals); %d of %d pairs alike (mean leaf within 6)\n", varied, lands_n, alike, pairs);
        CHECK(lands_n >= 16 && varied * 10 >= lands_n * 8, "a meadow is not one colour: %d of %d lands show 3 colours or more", varied, lands_n);
        CHECK(pairs >= 100 && alike * 4 <= pairs, "lands' leaves differ: a quarter of the pairs alike at most (%d of %d)", alike, pairs);

        /* petals: the model against the research, then the world against the model */
        static const char *const pn[4] = {"red", "yellow", "blue", "white"};
        int pl[4], belt[4], top[4], dry[4], ww[4];
        petal_shares(8, 5, 5, pl); petal_shares(8, 5, 14 + 8 * 24 / 15, belt); petal_shares(0, 5, 40, top); petal_shares(8, 15, 5, dry); petal_shares(15, 0, 5, ww);
        printf("petals of 100: plains %d %d %d %d, bumblebees' heights %d %d %d %d, the coldest %d %d %d %d, dry %d %d %d %d, warm and wet %d %d %d %d\n",
               pl[0] * 100 / 256, pl[1] * 100 / 256, pl[2] * 100 / 256, pl[3] * 100 / 256, belt[0] * 100 / 256, belt[1] * 100 / 256, belt[2] * 100 / 256, belt[3] * 100 / 256,
               top[0] * 100 / 256, top[1] * 100 / 256, top[2] * 100 / 256, top[3] * 100 / 256, dry[0] * 100 / 256, dry[1] * 100 / 256, dry[2] * 100 / 256, dry[3] * 100 / 256,
               ww[0] * 100 / 256, ww[1] * 100 / 256, ww[2] * 100 / 256, ww[3] * 100 / 256);
        CHECK(pl[0] >= 31 && pl[0] <= 51 && pl[1] >= 64 && pl[1] <= 95 && pl[2] >= 36 && pl[2] <= 61 && pl[3] >= 72 && pl[3] <= 108,
              "the plains' flowers as the world's floras (Weevers 1952: red 12-20%%, yellow 25-37%%, blue 14-24%%, white 28-42%%)");
        CHECK(belt[2] >= pl[2] + 20 && belt[2] > belt[0], "more blue where the bumblebees lead, the cool heights (Weevers' mountain floras; Arctic bumblebees): %d against %d", belt[2], pl[2]);
        CHECK(top[2] < pl[2] && top[1] + top[3] >= 179, "the coldest ground's flies: white and yellow 70%% or more, blue less (Arnold et al. 2009): %d, blue %d", top[1] + top[3], top[2]);
        CHECK(dry[3] <= pl[3] - 26, "dry lands' flowers less white, more coloured (Dalrymple et al. 2020): white %d against %d", dry[3], pl[3]);
        CHECK(ww[3] > pl[3] && ww[0] > pl[0], "warm and wet: more white (moths, bats) and the birds' red: white %d, red %d", ww[3], ww[0]);
        bool fit = true;
        for (int z = 0; z < 4; z++) {
            double n = 0;
            for (int c = 0; c < 4; c++) n += pet_obs[z][c];
            printf("petals zone %d (%.0f):", z, n);
            for (int c = 0; c < 4; c++) {
                double o = pet_obs[z][c] / (n + 1e-9), e = pet_exp[z][c] / (n + 1e-9);
                printf(" %s %.2f (model %.2f)", pn[c], o, e);
                fit &= n >= 100 && fabs(o - e) <= 0.08;
            }
            printf("\n");
        }
        CHECK(fit, "each zone's flowers' colours as the model has them for its places (within 8 of 100, 100 flowers or more)");
        #undef BG
        #undef SAT
        #undef LUM
        #undef RG

        /* the palette's room: every season's tones fit (render.h TEX_PAL) */
        int most = 0;
        for (int s = 0; s < 4; s++) { render_season(s); if (tex_used > most) most = tex_used; }
        render_season(SUMMER);
        printf("palette: %d of %d at most over the seasons\n", most, TEX_PAL);
        CHECK(most <= TEX_PAL, "the tones fit the palette (%d of %d)", most, TEX_PAL);
    }

    if (dir) {                                              /* the plants round each form's spot as a walker sees them, summer and autumn */
        int keep = M.day;
        for (int pf = PF_FORB; pf < PF_N; pf++) for (int a = 0; a < 2; a++) {
            if (!at_x[pf] || pf == PF_MUSH || pf == PF_REED) continue;
            int x = at_x[pf], y = at_y[pf], z = at_z[pf];
            M.day = 4 + a * SEASON_D;
            world_load((float)x + 4000.5f, (float)z + 0.5f);   /* (away and back: its plants made in the season) */
            world_load((float)x + 0.5f, (float)z + 0.5f);
            for (int i = 0; i < 120; i++) { stand(x + 3, z); aim_at((float)x + 0.5f, (float)y + 0.4f, (float)z + 0.5f); press(0); }
            P.pitch -= 0.15f;
            toast_clear(); game_render_full(lcd);
            char nm[40]; snprintf(nm, sizeof nm, "meadow_%s_%s", form_name[pf], a ? "autumn" : "summer"); ppm(nm, lcd, SCREEN_W, SCREEN_H);
        }
        M.day = keep;
        render_season(SUMMER);
    }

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
        int hue = pf == PF_MUSH ? -1 : ps_t(plant_shape(pf, x, y, z)) | (form_flowers(pf) ? get(x, y, z) - FLOWER_R : 4) << 3;
        int s0 = inv_count(I_SEEDS), items0 = inv_all();
        if (!pick_at(x, y, z)) continue;
        picked++; logged += plant_events(t0, pf, hue) == 1;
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
    CHECK(picked >= 5 && logged == picked, "picking a wild plant logs its form and its colours (%d of %d)", logged, picked);
    CHECK(grass_n == 30 && seeds >= 4 && seeds <= 18, "tall grass gives a seed now and then (%d of %d)", seeds, grass_n);
    CHECK(reed_gain == 0, "a reed gives nothing (%d)", reed_gain);

    printf("flora: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
