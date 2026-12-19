/*
 * hal_fauna.c - wild ones made by their land (eco.c, kinds.c): no fixed species. A cell's grazers and hunters are body
 * masses the model evolved there (build/eco); what a wild one is and does follows from its mass and its land.
 *
 *   world    over a world's lands: the grazers are bigger in the cold (Bergmann) and in dry, open land (Jarman-Bell);
 *            they run from 0.1 kg to over 50 kg, the hunters from under 2 kg to over 21 kg; every body plan and every
 *            hunter's name (WEASEL, FOX, WILDCAT, WOLF, BIG CAT) comes up; at least 12 kinds (plan by mass decade)
 *   heads    the smaller of a cell's two kinds is met more often than its biomass share (n / M, Damuth)
 *   speed    a running animal's top speed by mass (Hirt 2017): rises from 1 kg to 60 kg, falls again by 500 kg
 *   wary     a bigger grazer runs from you further off and for longer, and takes more blows (M^1/4)
 *   prey     a 5 kg hunter takes a 2 kg grazer, not a 4 kg one, but its young; a 40 kg one takes a 60 kg grazer
 *   size     nose to tail as M^1/3: a 1.5 kg hare 0.4 blocks, a 100 kg deer 1.6
 *   herds    a big grazer of dry open land keeps in a herd of 3 or more, of a wet wood alone; a small one alone
 *   birds    no fixed species (kinds.c bird_body): within a way of life heavier in the cold (r > 0.5); more pointed
 *            wings in open land than in a wood at a like cold (+2 of 15 or more) and in the cold than the warm; darker
 *            the wetter (r < -0.5), lighter the warmer at a like wet; a robin's way 0.1-0.16 blocks long, a crow's
 *            0.3-0.45; a butterfly darker the colder (r < -0.5); a firefly's flashes 2-7 s, slower the colder
 *   life     one mass scale (life_kg): 1 mg to 500 kg, about 8% a step, every gene's mass carried over within half a
 *            step; over it lifespan ~ M^0.25 (R2) and density ~ M^-0.58 (R3), fitted slopes within 10%; a cold-blooded
 *            one's pace a Q10 of 2-3; a mouse out at night, a deer at dusk, a frog resting under 13 C; a 6 kg fox's
 *            prey window 0.01-2 kg, wider apart in water, a pack's reaching its own size
 *
 *   small    the small slots' kinds (LIFE.md 3): a frog, a frog in water, a bat, a dragonfly, a heron and a mouse each
 *            drawn alone 3-7 blocks off in three lands: the nearest other drawing is its own kind in 9 of 10 at least,
 *            each stands out from the ground under it (0.12 of full a channel or more; a sitting bird 0.15), and a bird
 *            or butterfly is taken for a new kind at most once in 18
 *   found    tiny life found at a glance (the readability pass): a frog, a mouse, a heron, a dragonfly, a sitting bird
 *            by day and a worm at dawn in rain and on a soaked night, 3 blocks off in three lands, against the same view
 *            without it: 12 ray pixels or more, 2 across (Johnson: detect), a quarter at 3:1 against what they cover
 *            (WCAG 1.4.11, the flare scaled to the view's light) or as much by contrast times area (Ricco)
 *   cave     step 10 (LIFE.md 10), the same bar under the ground: a cave cricket, a blind white fish, guano, pale fungus, a den's
 *            bones, a sleeping den hunter, each in the zone that shows it, 3 sites, against the view without it
 *   webs     step 10, spiders: found at a glance (an orb at a cave's mouth, a tangle in a deep room, a web in a wood at dawn with dew
 *            and by day, a spider on its web) by the same bar; and the rules: prey 0 gives no web and more prey more, in caves none
 *            under life 12 and more with life, an orb only at a mouth, dew only at dawn and never in rain, a broken web stays gone and
 *            returns, a walk through a web ends where it would without it
 *
 * usage: build/fauna [DIR]   (exit status 1 on a failure; DIR: lineup.ppm, wild ones of 0.5 to 100 kg side by side;
 *        birds0..2a/b.ppm, the eight ways of life sitting, and four passing over, in a cold, a middling and a warm wet land;
 *        found_KIND_N.ppm: each found scene before and after, 4x; small.ppm: each small kind 3 blocks off as on the screen, in the
 *        three lands; small0.ppm, small1.ppm: the new kinds side by side, then in their other media with a bird and a butterfly)
 */
#ifndef WEB_SEED
#define WEB_SEED 4246          /* the cave-web pass's world (was 4242 until the dungeons went: the world changed in their columns and the sample with it) */
#endif
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

static int checks, fails;
uint32_t hal_time_us(void) { return 0; }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int gene_of_kg(float kg) { return (int)lroundf(255.0f * log10f(kg / 0.1f) / 3.7f); }

static double corr(const double *s)                    /* s: n, x, y, xy, xx, yy */
{
    double n = s[0];
    return (n * s[3] - s[1] * s[2]) / sqrt((n * s[4] - s[1] * s[1]) * (n * s[5] - s[2] * s[2]) + 1e-12);
}

static void ppm(const char *path, const uint16_t *fb)
{
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = fb[i];
        unsigned char rgb[3] = {(unsigned char)((c >> 11 & 31) * 255 / 31), (unsigned char)((c >> 5 & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}
/* Before and after side by side, the 64 x 48 pixels round (cx, cy), each drawn 4 x 4: what a tiny one adds to the view. */
static void ppm_pair(const char *path, const uint16_t *a, const uint16_t *b, int cx, int cy)
{
    enum { W = 64, H = 48, Z = 4 };
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", 2 * W * Z + Z, H * Z);
    for (int y = 0; y < H * Z; y++) for (int x = 0; x < 2 * W * Z + Z; x++) {
        int side = x >= W * Z + Z, sx = cx - W / 2 + (side ? x - W * Z - Z : x) / Z, sy = cy - H / 2 + y / Z;
        uint16_t c = x >= W * Z && x < W * Z + Z ? 0xFFFF : sx < 0 || sy < 0 || sx >= SCREEN_W || sy >= SCREEN_H ? 0 : (side ? b : a)[sy * SCREEN_W + sx];
        unsigned char rgb[3] = {(unsigned char)((c >> 11 & 31) * 255 / 31), (unsigned char)((c >> 5 & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void lineup(const char *dir)                 /* grazers of 0.5, 3, 15, 60 and 100 kg of a dry land, hunters of 1.5, 6, 40 kg, on a field */
{
    int sx = ffloor(P.x), sz = ffloor(P.z), gy = colh_at(sx, sz);
    for (int dz = -12; dz <= 12; dz++) for (int dx = -4; dx <= 20; dx++) {
        set_block(sx + dx, gy - 1, sz + dz, GRASS);
        for (int y = gy; y < gy + 12 && y < WH; y++) set_block(sx + dx, y, sz + dz, AIR);
    }
    P.x = (float)sx + 0.5f; P.z = (float)sz + 0.5f; P.y = (float)gy; P.yaw = 0.0f; P.pitch = -0.15f;
    M.tod = LK_DAY_LEN / 3;
    for (int i = 0; i < 30; i++) { input_t in = {0}; runner_step(in); }
    mobs_clear();
    static const float kg[8] = {0.5f, 3, 15, 60, 100, 1.5f, 6, 40};
    for (int i = 0; i < 8; i++) {
        mob_t *m = &mobs[i];
        memset(m, 0, sizeof *m);
        m->gene = (uint8_t)gene_of_kg(kg[i]); m->home = 7 << 4 | 3;
        m->type = (uint8_t)(i < 5 ? kind_type(m->gene) : MOB_FOX); m->hp = 10;
        m->x = (float)sx + 4.5f + (i < 5 ? 0.0f : 2.5f); m->z = (float)sz + 0.5f + (float)(i < 5 ? i : i - 5) * 1.6f - 3.2f; m->y = (float)gy;
        m->mx = 0; m->mz = 1; m->fed = 200;
    }
    static uint16_t fb[SCREEN_W * SCREEN_H];
    game_render_full(fb);
    char path[256];
    snprintf(path, sizeof path, "%s/lineup.ppm", dir);
    ppm(path, fb);
    /* birds: the eight ways of life in three lands, sitting in a row 3 blocks off, and four passing over */
    static const int lands[3][2] = {{0, -5000}, {0, 0}, {3000, 3000}};
    for (int l = 0; l < 3; l++) {
        int bx = lands[l][0], bz = lands[l][1];
        for (int t = 0; t < 4000; t += 97) {                         /* the coldest, the middling and the warm wet land near */
            int x = bx + (t % 13) * 37, z = bz + t / 13 * 41, h = kind_home(x, z), c = h >> 4, w = h & 15;
            if ((l == 0 && c >= 12) || (l == 1 && c >= 6 && c <= 9) || (l == 2 && c <= 4 && w >= 9)) { bx = x; bz = z; break; }
        }
        world_load((float)bx + 0.5f, (float)bz + 0.5f);
        int gy = colh_at(bx, bz);
        for (int dz = -6; dz <= 6; dz++) for (int dx = -2; dx <= 10; dx++) {
            set_block(bx + dx, gy - 1, bz + dz, GRASS);
            for (int y = gy; y < gy + 10 && y < WH; y++) set_block(bx + dx, y, bz + dz, AIR);
        }
        P.x = (float)bx + 0.5f; P.z = (float)bz + 0.5f; P.y = (float)gy; P.yaw = 0.0f; P.pitch = -0.35f;
        for (int i = 0; i < 4; i++) { input_t in = {0}; runner_step(in); }   /* the camera there */
        for (int k = 0; k < 2; k++) {                                /* six slots: the first six ways, then the last two and three over */
            static const int8_t row[2][6] = {{0, 1, 2, 3, 4, 5}, {6, 7, -3, -5, -6, -1}};
            mobs_clear(); small_clear();
            for (int i = 0; i < 6; i++) {
                int s = row[k][i];
                small_put_as(bx + 3 + 2 * (i / 3), bz - 1 + i % 3 + (i / 3) * (i % 3 - 1), s < 0 ? -s : s, s < 0);
            }
            static uint16_t fb2[SCREEN_W * SCREEN_H];
            game_render_full(fb2);
            snprintf(path, sizeof path, "%s/birds%d%c.ppm", dir, l, 'a' + k);
            ppm(path, fb2);
        }
        int h = kind_home(bx, bz);
        printf("birds%d.ppm: cold %d, wet %d, trees %d\n", l, h >> 4, h & 15, tree_share(bx, bz));
    }
}

/* Small life told apart at game size (LIFE.md step 3): each kind drawn alone 3, 5 and 7 blocks off in three lands, two
   of each, against the same view empty; what is left on the screen is its drawing: its box squeezed to 6x6 cells
   (how much of each is filled), the box's shape and its mean colour. Each drawing's nearest other must be of its own
   kind. (A field's own dots, flowers and grass, are not there: the field is cleared to grass.) */
enum { RK_SIT, RK_FLY, RK_BFLY, RK_FROG, RK_FROGW, RK_BAT, RK_DART, RK_HERON, RK_MOUSE, RK_N };
static const char *const rk_name[RK_N] = {"bird", "bird flying", "butterfly", "frog", "frog in water", "bat", "dragonfly", "heron", "mouse"};
static const int rk_kind[RK_N] = {SK_BIRD, SK_BIRD, SK_FLY, SK_FROG, SK_FROG, SK_BAT, SK_DART, SK_HERON, SK_MOUSE};
#define NF 41
static int box[4];                                  /* the last drawing's box on the screen */
static double contrast;                              /* the last drawing's colour against the ground under it (0..1 a channel) */
static bool drawing(const uint16_t *a, const uint16_t *b, float *f)   /* b with it, a without: its features */
{
    contrast = 0;
    int x0 = SCREEN_W, y0 = SCREEN_H, x1 = -1, y1 = -1, n = 0;
    double r = 0, g = 0, bl = 0;
    for (int y = 0; y < SCREEN_H; y++) for (int x = 0; x < SCREEN_W; x++) {
        uint16_t c = b[y * SCREEN_W + x];
        if (c == a[y * SCREEN_W + x]) continue;
        if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
        r += (c >> 11 & 31) / 31.0; g += (c >> 5 & 63) / 63.0; bl += (c & 31) / 31.0; n++;
        uint16_t u = a[y * SCREEN_W + x];
        double dr = (c >> 11 & 31) / 31.0 - (u >> 11 & 31) / 31.0, dg = (c >> 5 & 63) / 63.0 - (u >> 5 & 63) / 63.0, db = (c & 31) / 31.0 - (u & 31) / 31.0;
        contrast += sqrt((dr * dr + dg * dg + db * db) / 3);
    }
    if (!n) return false;
    contrast /= n;
    box[0] = x0; box[1] = y0; box[2] = x1; box[3] = y1;
    int w = x1 - x0 + 1, h = y1 - y0 + 1;
    memset(f, 0, NF * sizeof *f);
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++)
        if (b[y * SCREEN_W + x] != a[y * SCREEN_W + x]) f[(y - y0) * 6 / h * 6 + (x - x0) * 6 / w] += 36.0f / (float)(w * h);
    f[36] = 1.5f * logf((float)h / (float)w);
    f[37] = (float)(2 * r / n); f[38] = (float)(2 * g / n); f[39] = (float)(2 * bl / n);
    f[40] = 0.4f * logf((float)n);                      /* how big: it shrinks with distance, so it weighs little */
    return true;
}

static void small_read(const char *dir)
{
    static float feat[RK_N * 18][NF];
    static int cls[RK_N * 18];
    static uint16_t fa[SCREEN_W * SCREEN_H], fb[SCREEN_W * SCREEN_H], sheet[3 * 40 * RK_N * 40];
    int n = 0, ncon[RK_N] = {0}, px1 = 0, pz1 = 0, py1 = 0;
    double con[RK_N] = {0};
    static const int lands[3][2] = {{0, -5000}, {0, 0}, {3000, 3000}};
    for (int l = 0; l < 3; l++) {
        int bx = lands[l][0], bz = lands[l][1];
        for (int t = 0; t < 4000; t += 97) {
            int x = bx + (t % 13) * 37, z = bz + t / 13 * 41, h = kind_home(x, z), c = h >> 4, w = h & 15;
            if ((l == 0 && c >= 12) || (l == 1 && c >= 6 && c <= 9) || (l == 2 && c <= 4 && w >= 9)) { bx = x; bz = z; break; }
        }
        world_load((float)bx + 0.5f, (float)bz + 0.5f);
        int gy = colh_at(bx, bz);
        for (int dz = -8; dz <= 8; dz++) for (int dx = -2; dx <= 12; dx++) {
            set_block(bx + dx, gy - 1, bz + dz, GRASS);
            for (int y = gy; y < gy + 12 && y < WH; y++) set_block(bx + dx, y, bz + dz, AIR);
        }
        P.x = (float)bx + 0.5f; P.z = (float)bz + 0.5f; P.y = (float)gy; P.yaw = 0.0f; P.pitch = -0.2f;
        M.tod = LK_DAY_LEN / 3;
        for (int i = 0; i < 4; i++) { input_t in = {0}; runner_step(in); }
        for (int k = 0; k < RK_N; k++) for (int d = 3; d <= 7; d += 2) for (int v = 0; v < 2; v++) {
            int x = bx + d, z = bz + (v ? 1 : -1), y = gy, med = LM_GROUND;
            if (k == RK_FROGW) { set_block(x, gy - 1, z, WATER); med = LM_WATER; }
            mobs_clear(); small_clear();
            game_render_full(fa);
            if (k == RK_SIT) small_put_as(x, z, (l * 3 + d + v * 4) % NSONG, false);
            else if (k == RK_FLY) small_put_as(x, z, (l * 3 + d + v * 4) % NSONG, true);
            else if (k == RK_BFLY) small_put_fly(x, z, v);
            else small_put_kind(x, rk_kind[k] == SK_BAT ? gy - 2 : y, z, rk_kind[k], med, v);
            game_render_full(fb);
            if (k == RK_FROGW) set_block(x, gy - 1, z, GRASS);
            if (drawing(fa, fb, feat[n])) {
                con[k] += contrast; ncon[k]++; cls[n++] = k;
                if (d == 3 && v == 0) for (int y = 0; y < 40; y++) for (int x = 0; x < 40; x++) {   /* the sheet: 40x40 round it, as on the screen */
                    int sx = (box[0] + box[2]) / 2 - 20 + x, sy = (box[1] + box[3]) / 2 - 20 + y;
                    sheet[(l * 40 + y) * (RK_N * 40) + k * 40 + x] = sx >= 0 && sx < SCREEN_W && sy >= 0 && sy < SCREEN_H ? fb[sy * SCREEN_W + sx] : 0;
                }
            }
        }
        if (l == 1) px1 = bx, pz1 = bz, py1 = gy;
    }
    int ok[RK_N] = {0}, all[RK_N] = {0}, as[RK_N][RK_N] = {{0}};
    for (int i = 0; i < n; i++) {
        int best = -1; float bd = 1e30f;
        for (int j = 0; j < n; j++) {
            if (j == i) continue;
            float d = 0;
            for (int q = 0; q < NF; q++) d += (feat[i][q] - feat[j][q]) * (feat[i][q] - feat[j][q]);
            if (d < bd) { bd = d; best = j; }
        }
        int a = cls[i], b = rk_kind[cls[best]] == rk_kind[a] ? a : cls[best];   /* a frog in water for a frog: still a frog */
        all[a]++; ok[a] += b == a; as[a][b]++;
    }
    if (dir) {                                           /* the pictures: the new kinds 3 blocks off, side by side (small0), and in their other media with a bird and a butterfly (small1) */
        int bx = px1, bz = pz1, gy = py1;
        char path[256];
        world_load((float)bx + 0.5f, (float)bz + 0.5f);
        P.x = (float)bx + 0.5f; P.z = (float)bz + 0.5f; P.y = (float)gy; P.yaw = 0.0f; P.pitch = -0.45f;
        for (int i = 0; i < 4; i++) { input_t in = {0}; runner_step(in); }
        mobs_clear(); small_clear();
        small_put_kind(bx + 3, gy, bz - 1, SK_FROG, LM_GROUND, 0); small_put_kind(bx + 3, gy, bz, SK_MOUSE, LM_GROUND, 0);
        small_put_kind(bx + 3, gy, bz + 1, SK_DART, LM_AIR, 0); small_put_kind(bx + 4, gy, bz + 2, SK_HERON, LM_GROUND, 0);
        game_render_full(fb);
        snprintf(path, sizeof path, "%s/small0.ppm", dir); ppm(path, fb);
        set_block(bx + 3, gy - 1, bz - 1, WATER);
        small_clear();
        small_put_kind(bx + 3, gy, bz - 1, SK_FROG, LM_WATER, 0); small_put_kind(bx + 3, gy, bz, SK_MOUSE, LM_SOIL, 0);
        small_put_kind(bx + 4, gy - 2, bz, SK_BAT, LM_AIR, 0); small_put_kind(bx + 3, gy, bz + 2, SK_DART, LM_AIR, 1);
        small_put_as(bx + 3, bz + 1, SONG_SWEEP, false); small_put_fly(bx + 3, bz - 2, 0);
        game_render_full(fb);
        snprintf(path, sizeof path, "%s/small1.ppm", dir); ppm(path, fb);
        {   /* store.ppm: your open food at night after two years (LIFE.md 9): chests with the lid up, a mouse or two, droppings round them */
            small_clear(); set_block(bx + 3, gy - 1, bz - 1, GRASS);
            eco_clear();
            for (int i = 0; i < 6; i++) set_block(bx + 4 + i % 3, gy, bz - 1 + i / 3, CROP2);
            int64_t base = (int64_t)M.day * 15 / 4;
            for (int d = 0; d < 700; d++) {
                int64_t f = ((base + d) * 4 * LK_DAY_LEN + 14) / 15;
                M.day = (uint32_t)(f / LK_DAY_LEN); M.tod = (uint32_t)(f % LK_DAY_LEN);
                for (int i = 0; i < 200; i++) eco_tick();
            }
            M.tod = (uint32_t)night_start() + LK_DAY_LEN / 1440 * 8;
            for (uint32_t fr = 0; fr < 160; fr++) small_tick(fr);
            for (int i = 0; i < 4; i++) { input_t in = {0}; runner_step(in); }
            P.x = (float)bx - 1.5f; P.z = (float)bz + 0.5f; P.y = (float)gy; P.yaw = 0.0f; P.pitch = -0.5f;
            {   /* the eye stands west of the chests and looks between the mouse nearest them and the chest it came to, a little under it (the region's card covers the lower middle) */
                small_see_t m, best = {0};
                float bd = 1e9f;
                for (int k = 0; k < SMALL_N * 3; k++) {
                    if (!small_see(k, &m) || m.kind != SK_MOUSE || m.medium != LM_GROUND) continue;
                    float d = fabsf(m.x - ((float)bx + 5.5f)) + fabsf(m.z - ((float)bz + 0.5f));
                    if (d < bd) { bd = d; best = m; }
                }
                if (bd < 1e8f) {
                    float tx = (best.x + (float)bx + 5.5f) * 0.5f, tz = (best.z + (float)bz + 0.5f) * 0.5f;
                    P.x = tx - 6.0f; P.z = tz; P.y = (float)colh_at(ffloor(P.x), ffloor(P.z)); P.yaw = 0.0f;
                    P.pitch = atan2f(best.y - (P.y + 1.6f), 6.0f) - 0.2f;
                }
            }
            toast_clear();
            game_render_full(fb);
            snprintf(path, sizeof path, "%s/store.ppm", dir); ppm(path, fb);
            printf("store.ppm: 6 open chests, %d mice came\n", small_mice);
            for (int i = 0; i < 6; i++) set_block(bx + 4 + i % 3, gy, bz - 1 + i / 3, AIR);
            eco_clear(); small_clear();
        }
        snprintf(path, sizeof path, "%s/small.ppm", dir);   /* each kind 3 blocks off in the cold, the middling and the warm wet land, as on the screen */
        FILE *f = fopen(path, "wb");
        if (f) {
            fprintf(f, "P6\n%d %d\n255\n", RK_N * 40 * 3, 120 * 3);
            for (int y = 0; y < 360; y++) for (int x = 0; x < RK_N * 120; x++) {
                uint16_t c = sheet[(y / 3) * (RK_N * 40) + x / 3];
                unsigned char rgb[3] = {(unsigned char)((c >> 11 & 31) * 255 / 31), (unsigned char)((c >> 5 & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)};
                fwrite(rgb, 1, 3, f);
            }
            fclose(f);
        }
        set_block(bx + 3, gy - 1, bz - 1, GRASS);
    }
    printf("small life told apart (nearest other drawing its own kind, of 18 each):");
    for (int k = 0; k < RK_N; k++) printf(" %s %d/%d", rk_name[k], ok[k], all[k]);
    printf("\n  against the ground (0..1):");
    for (int k = 0; k < RK_N; k++) printf(" %s %.2f", rk_name[k], ncon[k] ? con[k] / ncon[k] : 0);
    printf("\n");
    for (int k = 0; k < RK_N; k++) for (int j = 0; j < RK_N; j++)
        if (j != k && as[k][j]) printf("  %s taken for %s %d times\n", rk_name[k], rk_name[j], as[k][j]);
    for (int k = RK_FROG; k < RK_N; k++) {
        double c = ncon[k] ? con[k] / ncon[k] : 0;
        CHECK(all[k] >= 14 && ok[k] * 10 >= all[k] * 9, "a %s tells apart from the rest at game size (%d of %d drawn)", rk_name[k], ok[k], all[k]);
        CHECK(c >= 0.12, "a %s stands out from the ground under it (%.2f; a sitting bird %.2f)", rk_name[k], c, ncon[RK_SIT] ? con[RK_SIT] / ncon[RK_SIT] : 0);
    }
    for (int k = 0; k < RK_FROG; k++) {
        int as_new = 0;
        for (int j = RK_FROG; j < RK_N; j++) as_new += as[k][j];
        CHECK(all[k] >= 16 && as_new <= 1, "a %s is not taken for a new kind (%d of %d)", rk_name[k], as_new, all[k]);
    }
}

/* Found at a glance (the readability pass): each tiny kind 3 blocks off where the player meets it (a frog and a mouse
   on grass and on sand by day, a heron, a dragonfly and a sitting bird on grass by day, a worm on grass and on dirt at
   dawn in the rain and on a soaked night by a held torch), in three lands, two spots each, drawn against the same view
   without it. Its drawing must be found, not a speck: at least FOUND_PX of the 160x120 ray grid's pixels, 2 across its
   narrowest (Johnson 1958: detection takes a cycle, 2 pixels, across the critical dimension; recognition 3-4 cycles),
   and a quarter of them at a 3:1 luminance ratio or more against what they cover (WCAG 2.1 SC 1.4.11, non-text
   contrast; Blackwell 1946: the smaller a target, the more contrast it needs). */
#define FOUND_PX 12
static double lum565(uint16_t c)                    /* relative luminance (WCAG): sRGB to linear */
{
    double ch[3] = {(c >> 11 & 31) / 31.0, (c >> 5 & 63) / 63.0, (c & 31) / 31.0};
    for (int i = 0; i < 3; i++) ch[i] = ch[i] <= 0.04045 ? ch[i] / 12.92 : pow((ch[i] + 0.055) / 1.055, 2.4);
    return 0.2126 * ch[0] + 0.7152 * ch[1] + 0.0722 * ch[2];
}
typedef struct { double px, across, pop; } found_t;
static bool found(const uint16_t *a, const uint16_t *b, int cx, int cy, found_t *f)   /* within 40 pixels of (cx, cy) */
{
    int x0 = SCREEN_W, y0 = SCREEN_H, x1 = -1, y1 = -1, n = 0, pop = 0, nm = 0;
    double m = 0;
    for (int y = cy - 40; y <= cy + 40; y++) for (int x = cx - 40; x <= cx + 40; x++)
        if (x >= 0 && y >= 0 && x < SCREEN_W && y < SCREEN_H) { m += lum565(a[y * SCREEN_W + x]); nm++; }
    m = nm ? m / nm : 0;
    double flare = 0.05 * (m < 0.18 ? m / 0.18 : 1);   /* WCAG's flare for a screen whose white is 1; an eye adapted to a dim view takes
                                                          its mean for middle grey (18%), so the flare shrinks with the view's light */
    for (int y = cy - 40; y <= cy + 40; y++) for (int x = cx - 40; x <= cx + 40; x++) {
        if (x < 0 || y < 0 || x >= SCREEN_W || y >= SCREEN_H) continue;
        uint16_t c = b[y * SCREEN_W + x], u = a[y * SCREEN_W + x];
        if (c == u) continue;
        if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
        double lc = lum565(c), lu = lum565(u), r = lc > lu ? (lc + flare) / (lu + flare) : (lu + flare) / (lc + flare);
        n++; pop += r >= 3.0;
    }
    if (!n) { f->px = f->across = f->pop = 0; return false; }
    f->px = (double)n / (LK_SCALE * LK_SCALE);
    int w = x1 - x0 + 1, h = y1 - y0 + 1;
    f->across = (double)(w < h ? w : h) / LK_SCALE;
    f->pop = (double)pop / n;
    return true;
}
enum { FK_FROG, FK_MOUSE, FK_HERON, FK_DART, FK_BIRD, FK_WORM, FK_BAT, FK_MOTH, FK_HERONW, FK_HERONF, FK_DARTW, FK_STRIDER, FK_CRAY, FK_OTTERW, FK_OTTERB, FK_N };
static const char *const fk_name[FK_N] = {"frog", "mouse", "heron", "dragonfly", "sitting bird", "worm", "bat", "moths", "wading heron", "flying heron", "dragonfly over water", "water strider", "crayfish", "swimming otter", "otter on the bank"};
static void tiny_found(const char *dir, int part)   /* part 0: the first kinds; 1: the otter's (run last: what a scene leaves behind moves the next one's luck) */
{
    static const struct { int kind, ground, when; const char *name; } sc[] = {   /* when: 0 day, 1 dawn rain, 2 soaked night by a held torch, 3 dusk, 4 night */
        {FK_FROG, GRASS, 0, "grass by day"}, {FK_FROG, SAND, 0, "sand by day"}, {FK_MOUSE, GRASS, 0, "grass by day"}, {FK_MOUSE, SAND, 0, "sand by day"}, {FK_MOUSE, GRASS, 4, "grass at night"},
        {FK_HERON, GRASS, 0, "grass by day"}, {FK_DART, GRASS, 0, "grass by day"}, {FK_BIRD, GRASS, 0, "grass by day"},
        {FK_WORM, GRASS, 1, "grass at dawn in rain"}, {FK_WORM, DIRT, 1, "dirt at dawn in rain"},
        {FK_WORM, GRASS, 2, "grass on a soaked night, torch in hand"}, {FK_WORM, DIRT, 2, "dirt on a soaked night, torch in hand"},
        {FK_BAT, GRASS, 3, "the dusk sky"}, {FK_MOTH, GRASS, 4, "a torch at night"},
        {FK_HERONW, WATER, 0, "shallows by day"}, {FK_HERONW, WATER, 3, "shallows at dusk"}, {FK_HERONF, GRASS, 0, "the sky by day"}, {FK_DARTW, WATER, 0, "water by day"},
        {FK_STRIDER, WATER, 0, "water by day"}, {FK_CRAY, WATER, 0, "a stream bed by day"},
        {FK_OTTERW, WATER, 3, "water at dusk"}, {FK_OTTERW, WATER, 0, "water by day"}, {FK_OTTERB, GRASS, 3, "grass at dusk"}, {FK_OTTERB, GRASS, 0, "grass by day"},
    };
    enum { NSC = sizeof sc / sizeof sc[0] };
    if (part) { chosen_seed = 4242; start_world(1, MODE_CREATIVE); }   /* (the cave pass ended in a survival world: a fresh creative one, as the first pass had) */
    static uint16_t fa[SCREEN_W * SCREEN_H], fb[SCREEN_W * SCREEN_H];
    static const int lands[3][2] = {{0, -5000}, {0, 0}, {3000, 3000}};
    const uint32_t when_tod[5] = {LK_DAY_LEN / 3, LK_DAY_LEN / 60, LK_DAY_LEN * 85 / 100, (uint32_t)night_start() + LK_DAY_LEN / 1440 * 25, LK_DAY_LEN * 85 / 100};
    double px[NSC] = {0}, across[NSC] = {0}, pop[NSC] = {0}, worst[NSC];
    int ns[NSC] = {0};
    for (int s = 0; s < NSC; s++) worst[s] = 1e9;
    for (int l = 0; l < 3; l++) {
        int bx = lands[l][0], bz = lands[l][1];
        for (int t = 0; t < 4000; t += 97) {
            int x = bx + (t % 13) * 37, z = bz + t / 13 * 41, h = kind_home(x, z), c = h >> 4, w = h & 15;
            if ((l == 0 && c >= 12) || (l == 1 && c >= 6 && c <= 9) || (l == 2 && c <= 4 && w >= 9)) { bx = x; bz = z; break; }
        }
        for (int s = 0; s < NSC; s++) {
            if ((sc[s].kind >= FK_OTTERW) != part) continue;
            world_load((float)bx + 0.5f, (float)bz + 0.5f);
            int gy = colh_at(bx, bz);
            for (int dz = -8; dz <= 8; dz++) for (int dx = -2; dx <= 12; dx++) {
                set_block(bx + dx, gy - 1, bz + dz, dx >= 1 ? sc[s].ground : GRASS);
                if (dx >= 1 && sc[s].ground == WATER) set_block(bx + dx, gy - 2, bz + dz, GRAVEL);
                for (int y = gy; y < gy + 12 && y < WH; y++) set_block(bx + dx, y, bz + dz, AIR);
            }
            if (sc[s].kind == FK_MOTH) set_block(bx + 3, gy, bz, TORCH);   /* the light, in both views */
            climate_hold(sc[s].when == 1 ? 200 : 0, 0); soil_hold = sc[s].when ? SOIL_MAX : SOIL_FREE;
            P.inv[0] = sc[s].when == 2 ? (slot_t){TORCH, 1, 0} : (slot_t){0}; P.sel = 0;
            M.tod = when_tod[sc[s].when];
            P.x = (float)bx + 0.5f; P.z = (float)bz + 0.5f; P.y = (float)gy; P.yaw = 0.0f; P.pitch = sc[s].kind == FK_BAT ? 0.75f : sc[s].kind == FK_DART ? -0.4f : -0.62f;   /* the spot a little over the middle (a region's card covers the lower middle) */
            for (int i = 0; i < 4; i++) { input_t in = {0}; M.tod = when_tod[sc[s].when]; runner_step(in); }
            M.tod = when_tod[sc[s].when];
            for (int v = 0; v < 2; v++) {
                int x = bx + 3, z = bz + (v ? 1 : -1);
                sign_see_t w = {(float)x + 0.5f, (float)gy + 0.02f, (float)z + 0.5f, SG_WORM, (uint8_t)(sc[s].when == 1), (uint8_t)(v ? 2 : 5)};
                mobs_clear(); small_clear(); worms_only(NULL); toast_clear();
                if (sc[s].kind == FK_BAT || sc[s].kind == FK_HERONW || sc[s].kind == FK_HERONF || sc[s].kind == FK_DARTW || sc[s].kind == FK_OTTERW || sc[s].kind == FK_OTTERB) {   /* the eye follows it: looking at where it is now, a little under it (the region's card covers the lower middle) */
                    small_see_t b;
                    switch (sc[s].kind) {
                    case FK_BAT: small_put_kind(x + 3, gy, z, SK_BAT, LM_AIR, v); break;
                    case FK_HERONW: small_put_kind(x, gy - 1, z, SK_HERON, LM_WATER, v); break;
                    case FK_HERONF: small_put_kind(x + 2, gy + 1, z, SK_HERON, LM_AIR, v); break;
                    case FK_OTTERW: small_put_otter(x, gy - 1, z, 0, 1 | 2 << 2, v); break;   /* swimming across the view */
                    case FK_OTTERB: small_put_otter(x, gy, z, 2, 3, v); break;
                    default: small_put_kind(x, gy, z, SK_DART, LM_AIR, v);
                    }
                    if (small_see(SMALL_OLD * 3, &b)) {
                        float dx = b.x - P.x, dy = b.y - (P.y + 1.6f), dz = b.z - P.z;
                        P.yaw = atan2f(dz, dx); P.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz)) - (sc[s].kind == FK_HERONW || sc[s].kind == FK_OTTERW || sc[s].kind == FK_OTTERB ? 0.08f : sc[s].kind == FK_BAT || sc[s].kind == FK_HERONF ? 0.2f : 0.25f);
                    }
                    small_clear();
                }
                if (sc[s].kind == FK_STRIDER || sc[s].kind == FK_CRAY) {   /* (the fish layer shows the last scan: let it drop the last scene's) */
                    fish_pin(0, 0, 0);
                    for (int i = 0; i < 9; i++) { input_t in = {0}; M.tod = when_tod[sc[s].when]; runner_step(in); }
                }
                game_render_full(fa);
                switch (sc[s].kind) {
                case FK_HERONW: small_put_kind(x, gy - 1, z, SK_HERON, LM_WATER, v); break;
                case FK_HERONF: small_put_kind(x + 2, gy + 1, z, SK_HERON, LM_AIR, v); break;
                case FK_OTTERW: small_put_otter(x, gy - 1, z, 0, 1 | 2 << 2, v); break;
                case FK_OTTERB: small_put_otter(x, gy, z, 2, 3, v); break;
                case FK_DARTW: small_put_kind(x, gy, z, SK_DART, LM_AIR, v); break;
                case FK_STRIDER: case FK_CRAY:
                    fish_pin(x, z, sc[s].kind == FK_CRAY ? 3 : 2);
                    for (int i = 0; i < 9; i++) { input_t in = {0}; M.tod = when_tod[sc[s].when]; runner_step(in); }
                    break;
                case FK_FROG: small_put_kind(x, gy, z, SK_FROG, LM_GROUND, v); break;
                case FK_MOUSE: small_put_kind(x, gy, z, SK_MOUSE, LM_GROUND, v); break;
                case FK_HERON: small_put_kind(x, gy, z, SK_HERON, LM_GROUND, v); break;
                case FK_DART: small_put_kind(x, gy, z, SK_DART, LM_AIR, v); break;
                case FK_BIRD: small_put_as(x, z, (l * 3 + v * 4) % NSONG, false); break;
                case FK_BAT: small_put_kind(x + 3, gy, z, SK_BAT, LM_AIR, v); break;   /* its loop 6 blocks off, over the walker's head */
                case FK_MOTH: small_put_moths(bx + 3, gy, bz, MOTH_PER); break;
                default: worms_only(&w);
                }
                game_render_full(fb);
                int cx, cy;
                float ox = (float)x + 0.5f, oy = (float)gy + 0.1f, oz = (float)z + 0.5f;   /* where it is now (a dragonfly darts about its spot) */
                small_see_t so;
                if (sc[s].kind == FK_MOTH) { ox = (float)bx + 3.5f; oy = (float)gy + 0.9f; oz = (float)bz + 0.5f; }   /* round the torch */
                else for (int k = 0; k < SMALL_N * 3; k++) if (small_see(k, &so)) { ox = so.x; oy = so.y + 0.05f; oz = so.z; break; }
                if (sc[s].kind == FK_STRIDER || sc[s].kind == FK_CRAY) { ox = (float)x + 0.5f; oy = (float)gy - 0.1f; oz = (float)z + 0.5f; }
                if (!render_project(ox, oy, oz, &cx, &cy)) continue;
                found_t f;
                found(fa, fb, cx, cy, &f);
                px[s] += f.px; across[s] += f.across; pop[s] += f.pop; ns[s]++;
                double sc_ = f.px < FOUND_PX ? f.px / FOUND_PX : f.across < 2 ? f.across / 2 : f.pop < 0.25 ? f.pop / 0.25 : 1;
                if (sc_ < worst[s]) worst[s] = sc_;
                if (dir && l == 1 && v == 0) {
                    char path[256];
                    snprintf(path, sizeof path, "%s/found_%s_%d.ppm", dir, fk_name[sc[s].kind], s);
                    for (char *q = path + strlen(dir); *q; q++) if (*q == ' ') *q = '_';
                    ppm_pair(path, fa, fb, cx, cy);
                    if (sc[s].kind >= FK_HERONW) { snprintf(path + strlen(path) - 4, 16, "_full.ppm"); ppm(path, fb); }   /* (the new kinds: the whole view too) */
                }
            }
            fish_pin(0, 0, 0);
            worms_field(); climate_hold(-1, -1); soil_hold = SOIL_FREE; P.inv[0] = (slot_t){0};
        }
    }
    for (int s = 0; s < NSC; s++) {
        if ((sc[s].kind >= FK_OTTERW) != part) continue;
        double n = ns[s] ? ns[s] : 1;
        printf("found 3 blocks off: %s on %s: %.1f px, %.1f across, %.0f%% at 3:1\n", fk_name[sc[s].kind], sc[s].name, px[s] / n, across[s] / n, 100 * pop[s] / n);
        CHECK(ns[s] == 6 && px[s] / n >= FOUND_PX && across[s] / n >= 2 && (pop[s] / n >= 0.25 || pop[s] / n * px[s] / n >= 2 * FOUND_PX),
              "a %s on %s is found, not a speck (%.1f px of %d, %.1f across of 2, %.0f%% at 3:1 of 25%%)", fk_name[sc[s].kind], sc[s].name, px[s] / n, FOUND_PX, across[s] / n, 100 * pop[s] / n);
    }
}

/* Found at a glance, under the ground (LIFE.md step 10): a cave cricket, a blind white fish, guano, pale fungus, a den's
   bones or stain and its sleeping hunter, 3 to 6 blocks off by a held torch (or by day at a den's mouth), against the same view
   with it taken out. The caves are carved: a stone box with a room (a deep one; a high one with a tunnel to an open
   trench, a roost) under a fed cell; the dens are the world's own. Same bar as tiny_found. */
enum { CF_CRICKET, CF_FISH, CF_GUANO, CF_PALE, CF_DENSIGN, CF_HUNTER, CF_N };
static const char *const cf_name[CF_N] = {"cave cricket", "blind white fish", "guano", "pale fungus", "den bones and stain", "sleeping den hunter"};
static const char *const cf_where[CF_N] = {"a deep room by torch", "a deep pool by torch", "a roost floor by torch", "a deep floor by torch", "a den's mouth by day", "a den in winter by day"};
static void aim_at(float x, float y, float z, float lift)
{
    float dx = x - P.x, dy = y - (P.y + 1.6f), dz = z - P.z;
    P.yaw = atan2f(dz, dx); P.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz)) - lift;
}
static bool cave_site(float sx, float sz, int i, int *bx, int *bz, int *gy)   /* the i-th window round the start: live, fed, and high enough to carve under */
{
    float cx = sx + (float)((i % 9) - 4) * 70.0f, cz = sz + (float)(i / 9 - 4) * 70.0f;
    world_load(cx, cz); world_stream_flush();
    P.x = cx + 0.5f; P.z = cz + 0.5f; P.y = (float)colh_at((int)cx, (int)cz); P.vx = P.vy = P.vz = 0;
    input_t in0 = {0}; runner_sim(in0);
    *bx = (int)cx; *bz = (int)cz; *gy = colh_at(*bx, *bz);
    return *gy >= 26 && *gy < 44 && cave_food(*bx, *bz) >= 60;
}
static int put_fail;
static void put(int x, int y, int z, int b) { if (get(x, y, z) != b && !set_block(x, y, z, b)) put_fail++; }
static void carve(int bx, int bz, int gy, bool roost, int *rf)   /* a room in the rock under a fed cell (few edits: the edit memory is 16 k) */
{
    *rf = gy - 11;
    int h = roost ? 5 : 3, x1 = roost ? 8 : 12;
    for (int dz = -5; dz <= 5; dz++) for (int dx = -2; dx <= x1; dx++) for (int y = *rf; y < *rf + h; y++) put(bx + dx, y, bz + dz, AIR);
    for (int t = 0; t < 4; t++) put(bx + 1 + 3 * (t & 1), *rf, bz + (t < 2 ? 3 : -3), TORCH);   /* the light (placed: a torch in the hand lights nothing) */
    if (roost) {
        for (int dx = x1; dx <= 20; dx++) for (int y = *rf; y < *rf + 3; y++) put(bx + dx, y, bz, AIR);   /* a tunnel to a trench cut to the sky */
        for (int dx = 14; dx <= 18; dx++) for (int dz = -2; dz <= 2; dz++) for (int y = *rf; y < gy + 2; y++) put(bx + dx, y, bz + dz, AIR);
    }
}
typedef struct { uint32_t seed; den_t d; int day; } found_den_t;
static int find_dens(found_den_t *out, int want)      /* dens of the world's own with a big hunter in them in winter: seed, place, a winter day */
{
    int n = 0;
    for (int sd = 1; sd <= 40 && n < want; sd++) {
        uint32_t seed = ((uint32_t)sd * 2654435761u & 0x3FFFFFFFu) | 1;
        chosen_seed = seed;
        start_world(1, MODE_SURVIVAL); S.nights = NIGHTS_NONE;
        float px = P.x, pz = P.z;
        for (int k = 0; k < 25 && n < want; k++) {
            float cx = px + (float)((k % 5) - 2) * 100.0f, cz = pz + (float)(k / 5 - 2) * 100.0f;
            world_load(cx, cz); world_stream_flush();
            P.x = cx + 0.5f; P.z = cz + 0.5f; P.y = (float)colh_at((int)cx, (int)cz);
            input_t in0 = {0}; runner_sim(in0);
            const den_t *dl;
            int nd = dens_list(&dl);
            for (int i = 0; i < nd && n < want; i++) {
                den_t d = dl[i];
                for (int day = 1; day < 400; day += 3) {
                    M.day = (uint16_t)day;
                    if (den_state(&d) == DS_ASLEEP && den_hunter(&d)) { out[n++] = (found_den_t){seed, d, day}; break; }
                }
            }
        }
    }
    return n;
}
static bool clear_line(float x0, float y0, float z0, float x1, float y1, float z1)   /* nothing solid between the two points */
{
    float dx = x1 - x0, dy = y1 - y0, dz = z1 - z0, len = sqrtf(dx * dx + dy * dy + dz * dz);
    int n = (int)(len / 0.2f);
    for (int i = 1; i < n; i++) {
        float t = (float)i / (float)n;
        if (bflag[get((int)floorf(x0 + dx * t), (int)floorf(y0 + dy * t), (int)floorf(z0 + dz * t))] & F_SOLID) return false;
    }
    return true;
}
static bool see_spot(float tx, float ty, float tz, float r, float *ox, float *oz)   /* open standing ground r or more blocks off with a clear line to the thing */
{
    for (int k = 0; k < 36; k++) {
        float a = (float)(k % 12) * 0.5236f + 0.3f, rr = r + (float)(k / 12) * 1.5f, x = tx + rr * cosf(a), z = tz + rr * sinf(a);
        int ix = (int)floorf(x), iz = (int)floorf(z), h = colh_at(ix, iz);
        if (h > WH - 4 || get(ix, h, iz) != AIR || get(ix, h + 1, iz) != AIR) continue;
        if (clear_line(x, (float)h + 1.6f, z, tx, ty + 0.15f, tz)) { *ox = x; *oz = z; return true; }
    }
    return false;
}
static void cave_found(const char *dir)
{
    static uint16_t fa[SCREEN_W * SCREEN_H], fb[SCREEN_W * SCREEN_H];
    enum { SITES = 3 };
    float spawn_x = P.x, spawn_z = P.z;
    found_den_t dens_found[SITES];
    int nd_found = find_dens(dens_found, SITES);
    double px[CF_N] = {0}, across[CF_N] = {0}, pop[CF_N] = {0};
    int ns[CF_N] = {0};
    for (int s = 0; s < CF_N; s++) for (int site = 0; site < SITES; site++) {
        found_t f;
        float tx = 0, ty = 0, tz = 0;
        bool got = false;
        climate_hold(0, 0); soil_hold = SOIL_FREE;
        if (s <= CF_PALE) {
            int bx, bz, gy, rf = 0, cand, start = site * 5, tries = 0;
        retry:
            chosen_seed = 4242; start_world(1, MODE_SURVIVAL); S.nights = NIGHTS_NONE;
            for (cand = start; cand < 150; cand++) {
                if (!cave_site(spawn_x, spawn_z, cand, &bx, &bz, &gy)) continue;
                carve(bx, bz, gy, s == CF_GUANO, &rf);
                if (cave_zone(bx + 3, rf, bz) == (s == CF_GUANO ? CZ_ROOST : CZ_DEEP)) break;
                start_world(1, MODE_SURVIVAL); S.nights = NIGHTS_NONE;
            }
            if (cand >= 81) continue;
            if (s == CF_FISH) for (int dz = -2; dz <= 2; dz++) for (int dx = 2; dx <= 6; dx++) { set_block(bx + dx, rf - 1, bz + dz, WATER); set_block(bx + dx, rf - 2, bz + dz, WATER); }
            mobs_clear(); small_clear(); signs_clear(); fish_clear(); dens_clear(); toast_clear();
            M.tod = LK_DAY_LEN / 3;
            P.x = (float)bx + 0.5f; P.z = (float)bz + 0.5f + (float)(site - 1) * 0.6f; P.y = (float)rf; P.yaw = 0; P.pitch = -0.4f; P.vx = P.vy = P.vz = 0;
            for (int i = 0; i < 40; i++) { input_t in = {0}; M.tod = LK_DAY_LEN / 3; runner_step(in); }
            mobs_clear(); small_clear();
            if (s == CF_CRICKET) {
                small_put_kind(bx + 3 + site, rf, bz + site - 1, SK_CRICKET, LM_GROUND, site);
                small_see_t o;
                for (int k = 0; k < SMALL_N * 3 && !got; k++) if (small_see(k, &o) && o.kind == SK_CRICKET) { tx = o.x; ty = o.y + 0.05f; tz = o.z; got = true; }
            } else if (s == CF_FISH) {
                fish_see_t o;
                for (int i = 0; i < 2000 && !got; i++) {
                    input_t in = {0}; M.tod = LK_DAY_LEN / 3; runner_step(in);
                    for (int k = 0; k < FISH_SEE && !got; k++) if (fish_see(k, &o) && o.kind == FV_BLIND) { tx = o.x; ty = o.y; tz = o.z; got = true; }
                }
            } else {
                sign_see_t o; float best = 1e9f;
                for (int k = 0; k < SIGN_SEE; k++)
                    if (signs_see(k, &o) && o.kind == (s == CF_GUANO ? SG_GUANO : SG_PALE)) {
                        float d2 = (o.x - P.x) * (o.x - P.x) + (o.z - P.z) * (o.z - P.z);
                        if (d2 >= 4 && d2 < best && d2 < 49) { best = d2; tx = o.x; ty = o.y; tz = o.z; got = true; }
                    }
            }
            if (!got && tries++ < 4) { start = cand + 1; goto retry; }   /* (a site where the thing did not show: try the next cave) */
            if (!got) continue;
            if (s == CF_HUNTER) {                          /* (it lies where it lies now: a hunter that woke at the step in is not the picture) */
                got = false;
                for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type == MOB_FOX && (mobs[i].pad0 & 12) == 12) { tx = mobs[i].x; ty = mobs[i].y + 0.2f; tz = mobs[i].z; got = true; }
                if (!got) continue;
            }
            aim_at(tx, ty, tz, 0.2f);
            game_render_full(fb);
            if (s == CF_CRICKET) small_clear(); else if (s == CF_FISH) fish_clear(); else signs_clear();
            game_render_full(fa);
        } else {
            if (nd_found <= site) continue;
            const found_den_t *fd = &dens_found[site];
            chosen_seed = fd->seed; start_world(1, MODE_SURVIVAL); S.nights = NIGHTS_NONE;
            den_t d = fd->d;
            world_load((float)d.x + 0.5f, (float)d.z + 0.5f); world_stream_flush();
            M.day = 4;
            { const den_t *q0; dens_list(&q0); }
            M.day = (uint16_t)fd->day;
            if (s == CF_DENSIGN) {                         /* by day, summer: the signs at its mouth */
                for (int day = 1; day < 400; day += 3) { M.day = (uint16_t)day; if (den_state(&d) == DS_AWAY) break; }
            }
            mobs_clear(); small_clear(); signs_clear(); fish_clear(); dens_clear(); toast_clear();
            float lx, lz;
            P.x = (float)d.x + 0.5f + 7.0f; P.z = (float)d.z + 0.5f; P.y = (float)colh_at(d.x + 7, d.z); P.vx = P.vy = P.vz = 0; P.hp = 20;
            M.tod = LK_DAY_LEN / 3;
            for (int i = 0; i < 200; i++) { input_t in = {0}; P.hp = 20; M.tod = LK_DAY_LEN / 3; runner_sim(in); }
            if (s == CF_DENSIGN) {
                sign_see_t o; float best = 1e9f;
                for (int k = 0; k < SIGN_SEE; k++)
                    if (signs_see(k, &o) && (o.kind == SG_BONES || o.kind == SG_MUSK || o.kind == SG_PRINTS)) {
                        float e2 = (o.x - (float)d.x) * (o.x - (float)d.x) + (o.z - (float)d.z) * (o.z - (float)d.z);
                        if (e2 < best) { best = e2; tx = o.x; ty = o.y; tz = o.z; got = true; }
                    }
                if (got && see_spot(tx, ty, tz, 4.0f, &lx, &lz)) { P.x = lx; P.z = lz; P.y = (float)colh_at((int)floorf(lx), (int)floorf(lz)); }
                else got = false;
            } else {
                for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type == MOB_FOX && (mobs[i].pad0 & 8)) { tx = mobs[i].x; ty = mobs[i].y + 0.2f; tz = mobs[i].z; got = true; }
                if (got && see_spot(tx, ty, tz, 3.0f, &lx, &lz)) { P.x = lx; P.z = lz; P.y = (float)colh_at((int)floorf(lx), (int)floorf(lz)); }
                else got = false;
            }
            if (!got) continue;
            if (s == CF_HUNTER && got) {                   /* a torch beside it, on the side to the walker (the den's inside is dark; a walker carries a light) */
                static const int off[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, -1}, {1, -1}, {-1, 1}};
                float bestd = 1e9f; int bx = 0, by = 0, bz = 0;
                for (int k = 0; k < 8; k++) {
                    int x = (int)floorf(tx) + off[k][0], z = (int)floorf(tz) + off[k][1], y = (int)floorf(ty - 0.2f);
                    for (int dy = -1; dy <= 1; dy++)
                        if (get(x, y + dy, z) == AIR && get(x, y + dy + 1, z) == AIR && (bflag[get(x, y + dy - 1, z)] & F_SOLID)) {
                            float e = ((float)x - P.x) * ((float)x - P.x) + ((float)z - P.z) * ((float)z - P.z);
                            if (e < bestd) { bestd = e; bx = x; by = y + dy; bz = z; }
                        }
                }
                if (bestd < 1e8f) set_block(bx, by, bz, TORCH);
            }
            for (int i = 0; i < 6; i++) { input_t in = {0}; M.tod = LK_DAY_LEN / 3; P.hp = 20; runner_step(in); }
            if (s == CF_HUNTER) {                          /* (it lies where it lies now: a hunter that woke at the step in is not the picture) */
                got = false;
                for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type == MOB_FOX && (mobs[i].pad0 & 12) == 12) { tx = mobs[i].x; ty = mobs[i].y + 0.2f; tz = mobs[i].z; got = true; }
                if (!got) continue;
            }
            aim_at(tx, ty, tz, 0.2f);
            game_render_full(fb);
            if (s == CF_DENSIGN) signs_clear(); else mobs_clear();
            game_render_full(fa);
        }
        int cx, cy;
        if (!render_project(tx, ty, tz, &cx, &cy)) continue;
        found(fa, fb, cx, cy, &f);
        px[s] += f.px; across[s] += f.across; pop[s] += f.pop; ns[s]++;
        if (dir && site == 0) {
            char path[256];
            snprintf(path, sizeof path, "%s/found_cave_%d.ppm", dir, s);
            ppm_pair(path, fa, fb, cx, cy);
            snprintf(path + strlen(path) - 4, 16, "_full.ppm"); ppm(path, fb);
        }
    }
    P.inv[0] = (slot_t){0}; climate_hold(-1, -1);
    for (int s = 0; s < CF_N; s++) {
        double n = ns[s] ? ns[s] : 1;
        printf("found under the ground: %s in %s: %.1f px, %.1f across, %.0f%% at 3:1 (%d views)\n", cf_name[s], cf_where[s], px[s] / n, across[s] / n, 100 * pop[s] / n, ns[s]);
        CHECK(ns[s] == SITES && px[s] / n >= FOUND_PX && across[s] / n >= 2 && (pop[s] / n >= 0.25 || pop[s] / n * px[s] / n >= 2 * FOUND_PX),
              "a %s in %s is found, not a speck (%.1f px of %d, %.1f across of 2, %.0f%% at 3:1 of 25%%)", cf_name[s], cf_where[s], px[s] / n, FOUND_PX, across[s] / n, 100 * pop[s] / n);
    }
}

/* ---------- webs (LIFE.md step 10): found at a glance, and the rules they keep ---------- */
enum { WF_ORB, WF_TANGLE, WF_DEW, WF_DAY, WF_SPIDER, WF_N };
static const char *const wf_name[WF_N] = {"orb web", "tangle web", "dewy web", "web", "spider on its web"};
static const char *const wf_where[WF_N] = {"a cave's mouth by day", "a deep room by torch", "a wood at dawn", "a wood by day", "a wood by day"};
static bool web_pick(float *tx, float *ty, float *tz, int want, int *gxo, int *gzo)   /* a web (kind want: 0 orb, 1 tangle, 2 any outside, 3 outside with a spider) 2 to 7 blocks off, a clear line */
{
    sign_see_t o;
    float best = 1e9f;
    bool got = false;
    for (int i = 0; i < WEB_GRID; i++) {
        if (!webs_see(i, &o)) continue;
        bool tang = o.look & WEB_TANGLE, surf = o.look & WEB_SURF;
        if (want == 0 ? (tang || surf) : want == 1 ? !tang || surf : want == 2 ? !surf : !(surf && (o.look & WEB_SPIDER))) continue;
        float d2 = (o.x - P.x) * (o.x - P.x) + (o.z - P.z) * (o.z - P.z);
        if (d2 < 6.0f || d2 > 40.0f || !clear_line(P.x, P.y + 1.6f, P.z, o.x, o.y, o.z)) continue;
        if (d2 < best) { best = d2; *tx = o.x; *ty = o.y; *tz = o.z; *gxo = (int)floorf(o.x / SIGN_G); *gzo = (int)floorf(o.z / SIGN_G); got = true; }
    }
    return got;
}
static void web_settle(uint32_t tod, int frames)
{
    for (int i = 0; i < frames; i++) { input_t in = {0}; M.tod = tod; runner_sim(in); }
    M.tod = tod;
}
static void web_found(const char *dir)
{
    static uint16_t fa[SCREEN_W * SCREEN_H], fb[SCREEN_W * SCREEN_H];
    enum { SITES = 3 };
    chosen_seed = 4242; start_world(1, MODE_SURVIVAL); S.nights = NIGHTS_NONE;
    float spawn_x = P.x, spawn_z = P.z;
    double px[WF_N] = {0}, across[WF_N] = {0}, pop[WF_N] = {0};
    int ns[WF_N] = {0};
    const uint32_t dawn = LK_DAY_LEN / 60, noon = LK_DAY_LEN / 3;
    int next_cand[2] = {0, 0};
    for (int s = 0; s < WF_N; s++) for (int site = 0; site < SITES; site++) {
        float tx = 0, ty = 0, tz = 0;
        int gx = 0, gz = 0;
        bool got = false;
        uint32_t tod = s == WF_DEW ? dawn : noon;
        climate_hold(0, 0); soil_hold = SOIL_FREE;
        chosen_seed = 4242; start_world(1, MODE_SURVIVAL); S.nights = NIGHTS_NONE;
        webs_nospider = 1;
        if (s <= WF_TANGLE) {
            int bx, bz, gy, rf = 0, cand;
            for (cand = next_cand[s]; cand < 150 && !got; cand++) {
                if (!cave_site(spawn_x, spawn_z, cand, &bx, &bz, &gy)) continue;
                carve(bx, bz, gy, s == WF_ORB, &rf);
                if (s == WF_ORB) for (int dz = -3; dz <= 3; dz++) for (int dx = 8; dx <= 20; dx++) for (int y = rf; y < rf + 3; y++) put(bx + dx, y, bz + dz, AIR);   /* a wide hall to the opening: more mouth */
                mobs_clear(); small_clear(); signs_clear(); fish_clear(); dens_clear(); toast_clear();
                P.x = (float)bx + (s == WF_ORB ? 10.5f : 0.5f); P.z = (float)bz + 0.5f; P.y = (float)rf; P.yaw = 0; P.pitch = -0.2f; P.vx = P.vy = P.vz = 0;
                web_settle(noon, 30);
                got = web_pick(&tx, &ty, &tz, s == WF_ORB ? 0 : 1, &gx, &gz);
                if (!got) { start_world(1, MODE_SURVIVAL); S.nights = NIGHTS_NONE; webs_nospider = 1; }
            }
            next_cand[s] = cand;
        } else {
            for (int k = site * 60; k < site * 60 + 300 && !got; k++) {
                float cx = spawn_x + (float)((k % 17) - 8) * 53.0f + (float)(site * 400), cz = spawn_z + (float)(k / 17 - 8) * 53.0f;
                world_load(cx, cz); world_stream_flush();
                int ix = (int)cx, iz = (int)cz;
                if (tree_share(ix, iz) < 12) continue;
                P.x = cx + 0.5f; P.z = cz + 0.5f; P.y = (float)colh_at(ix, iz); P.vx = P.vy = P.vz = 0;
                web_settle(tod, 6);
                float wx, wy, wz;
                int wgx, wgz;
                webs_nospider = s != WF_SPIDER;
                sign_see_t o;
                bool any = false;
                for (int i = 0; i < WEB_GRID && !any; i++) any = webs_see(i, &o) && (o.look & WEB_SURF) && (s != WF_SPIDER || (o.look & WEB_SPIDER));
                if (!any) continue;
                for (int i = 0; i < WEB_GRID && !got; i++) {
                    if (!webs_see(i, &o) || !(o.look & WEB_SURF) || (s == WF_SPIDER && !(o.look & WEB_SPIDER))) continue;
                    float lx, lz;
                    if (!see_spot(o.x, o.y, o.z, 3.0f, &lx, &lz)) continue;
                    P.x = lx; P.z = lz; P.y = (float)colh_at((int)floorf(lx), (int)floorf(lz)); P.vx = P.vy = P.vz = 0;
                    web_settle(tod, 4);
                    got = web_pick(&wx, &wy, &wz, s == WF_SPIDER ? 3 : 2, &wgx, &wgz);
                    if (got) { tx = wx; ty = wy; tz = wz; gx = wgx; gz = wgz; }
                }
            }
        }
        if (!got) { webs_nospider = 0; continue; }
        aim_at(tx, ty, tz, 0.25f);
        web_settle(tod, 2);
        webs_nospider = s != WF_SPIDER ? 1 : 0;
        game_render_full(fb);
        if (s == WF_SPIDER) { webs_nospider = 1; game_render_full(fa); }
        else { webs_break(gx, gz); game_render_full(fa); }
        webs_nospider = 0;
        int cx, cy;
        if (!render_project(tx, ty, tz, &cx, &cy)) continue;
        found_t f;
        found(fa, fb, cx, cy, &f);
        px[s] += f.px; across[s] += f.across; pop[s] += f.pop; ns[s]++;
        if (dir && site == 0) {
            char path[256];
            snprintf(path, sizeof path, "%s/found_web_%d.ppm", dir, s);
            ppm_pair(path, fa, fb, cx, cy);
            snprintf(path + strlen(path) - 4, 16, "_full.ppm"); ppm(path, fb);
        }
    }
    webs_nospider = 0; climate_hold(-1, -1);
    for (int s = 0; s < WF_N; s++) {
        double n = ns[s] ? ns[s] : 1;
        printf("found: %s in %s: %.1f px, %.1f across, %.0f%% at 3:1 (%d views)\n", wf_name[s], wf_where[s], px[s] / n, across[s] / n, 100 * pop[s] / n, ns[s]);
        CHECK(ns[s] == SITES && px[s] / n >= FOUND_PX && across[s] / n >= 2 && (pop[s] / n >= 0.25 || pop[s] / n * px[s] / n >= 2 * FOUND_PX),
              "a %s in %s is found, not a speck (%.1f px of %d, %.1f across of 2, %.0f%% at 3:1 of 25%%)", wf_name[s], wf_where[s], px[s] / n, FOUND_PX, across[s] / n, 100 * pop[s] / n);
    }
}

/* What the webs keep to (LIFE.md step 10). More prey, more webs, none where there is none (a web is an insect's sign:
   web_prey outside, cave_life under a roof); an orb only at a cave's mouth; dew only from dawn to about nine and never in
   rain; a broken web stays gone, then comes back; a web never holds a walker up. */
static void web_adv(uint32_t d64)             /* time on by d64 64ths of a day */
{
    uint64_t t = (uint64_t)M.tod + (uint64_t)LK_DAY_LEN * d64 / 64;
    M.day = (uint16_t)(M.day + t / LK_DAY_LEN); M.tod = (uint32_t)(t % LK_DAY_LEN);
}
static bool web_spot(int skip, uint32_t tod, float *sx, float *sz, float *wx, float *wy, float *wz, int *gx, int *gz)   /* a wood with a web in it and ground to stand on 3 blocks off */
{
    float x0 = P.x, z0 = P.z;
    int found_n = 0;
    for (int k = 0; k < 600; k++) {
        float cx = x0 + (float)((k % 25) - 12) * 47.0f, cz = z0 + (float)(k / 25 - 12) * 47.0f;
        world_load(cx, cz); world_stream_flush();
        int ix = (int)cx, iz = (int)cz;
        if (tree_share(ix, iz) < 12) continue;
        P.x = cx + 0.5f; P.z = cz + 0.5f; P.y = (float)colh_at(ix, iz); P.vx = P.vy = P.vz = 0;
        web_settle(tod, 6);
        sign_see_t o;
        for (int i = 0; i < WEB_GRID; i++) {
            if (!webs_see(i, &o) || !(o.look & WEB_SURF)) continue;
            float lx, lz;
            if (!see_spot(o.x, o.y, o.z, 3.0f, &lx, &lz)) continue;
            if (found_n++ < skip) continue;
            *sx = lx; *sz = lz; *wx = o.x; *wy = o.y; *wz = o.z; *gx = (int)floorf(o.x / SIGN_G); *gz = (int)floorf(o.z / SIGN_G);
            return true;
        }
    }
    return false;
}
static void webs_model(void)
{
    const uint32_t noon = LK_DAY_LEN / 3;
    chosen_seed = 4242; start_world(1, MODE_SURVIVAL); S.nights = NIGHTS_NONE;
    const float spawn_x = P.x, spawn_z = P.z;
    climate_hold(0, 0); soil_hold = SOIL_FREE;

    /* ---- outside: the chance follows the prey, and is none with none (the same squares at each prey) ---- */
    {
        static const int preys[6] = {0, 15, 40, 80, 160, 255};
        long sq = 0, wb[6] = {0};
        int on_pos = 0;
        for (int k = 0; k < 150; k++) {
            float cx = (float)((k % 15) - 7) * 700.0f + 11.0f, cz = (float)(k / 15 - 5) * 700.0f + 5.0f;
            world_load(cx, cz); world_stream_flush();
            P.x = cx + 0.5f; P.z = cz + 0.5f; P.y = (float)colh_at((int)cx, (int)cz); P.vx = P.vy = P.vz = 0;
            web_settle(noon, 6);
            if (webs_on() != 1) continue;
            on_pos++;
            sign_see_t o;
            int gx0 = (int)floorf(P.x / SIGN_G), gz0 = (int)floorf(P.z / SIGN_G);
            for (int dz = -10; dz <= 10; dz++) for (int dx = -10; dx <= 10; dx++) {
                if (!in_window((gx0 + dx) * SIGN_G, (gz0 + dz) * SIGN_G)) continue;
                sq++;
                for (int q = 0; q < 6; q++) { webs_prey_force = preys[q]; wb[q] += webs_square(gx0 + dx, gz0 + dz, &o); }
            }
        }
        webs_prey_force = -1;
        double r[6];
        for (int q = 0; q < 6; q++) r[q] = sq ? 1000.0 * (double)wb[q] / (double)sq : 0;
        printf("webs outside: %d places, %ld squares; webs per 1000 squares at prey 0 %.1f, 15 %.1f, 40 %.1f, 80 %.1f, 160 %.1f, 255 %.1f\n", on_pos, sq, r[0], r[1], r[2], r[3], r[4], r[5]);
        CHECK(sq >= 5000 && wb[0] == 0, "no prey, no web (%ld webs in %ld squares at prey 0)", wb[0], sq);
        CHECK(r[1] > 0 && r[2] > r[1] && r[3] > r[2] && r[4] > r[3] && r[5] >= r[4], "more prey, more webs (%.1f, %.1f, %.1f, %.1f, %.1f per 1000 squares)", r[1], r[2], r[3], r[4], r[5]);
    }

    /* ---- in the caves: the same by life; an orb only at the mouth ---- */
    {
        long cl[4] = {0}, cw[4] = {0}, orb_off = 0, tan_mouth = 0, orb_mouth = 0, tang = 0;
        int cand = 0, cand2 = 0, rooms = 0;
        for (int r = 0; r < 10; r++) {
            int bx, bz, gy, rf = 0;
            bool roost = (r & 1) && r < 8;
            chosen_seed = WEB_SEED; start_world(1, MODE_SURVIVAL); S.nights = NIGHTS_NONE;
            int *cp = r < 8 ? &cand : &cand2;
            for (; *cp < 150; (*cp)++) {
                if (r < 8) { if (cave_site(spawn_x, spawn_z, cand, &bx, &bz, &gy)) break; }
                else {                                         /* the last two: a cave under a poor cell, little to eat */
                    float cx = (float)((cand2 % 15) - 7) * 800.0f + 3.0f, cz = (float)(cand2 / 15 - 5) * 800.0f + 9.0f;
                    world_load(cx, cz); world_stream_flush();
                    P.x = cx + 0.5f; P.z = cz + 0.5f; P.y = (float)colh_at((int)cx, (int)cz); P.vx = P.vy = P.vz = 0;
                    { input_t in0 = {0}; runner_sim(in0); }
                    bx = (int)cx; bz = (int)cz; gy = colh_at(bx, bz);
                    if (gy >= 24 && gy < 44 && cave_food(bx, bz) < 40) break;
                }
            }
            if (*cp >= 150) break;
            (*cp)++;
            carve(bx, bz, gy, roost, &rf);
            if (roost) for (int dz = -3; dz <= 3; dz++) for (int dx = 8; dx <= 20; dx++) for (int y = rf; y < rf + 3; y++) put(bx + dx, y, bz + dz, AIR);
            mobs_clear(); small_clear(); signs_clear(); fish_clear(); dens_clear(); toast_clear();
            P.x = (float)bx + 6.5f; P.z = (float)bz + 0.5f; P.y = (float)rf; P.vx = P.vy = P.vz = 0;
            web_settle(noon, 30);
            rooms++;
            for (int dz = -5; dz <= 5; dz++) for (int dx = -2; dx <= 16; dx++) {
                int x = bx + dx, z = bz + dz, y = rf;
                if (get(x, y, z) != AIR || !(bflag[get(x, y - 1, z)] & F_SOLID)) continue;
                int zn = cave_zone(x, y, z);
                if (!zn) continue;
                int life = cave_life(x, y, z), b = life < 12 ? 0 : life < 30 ? 1 : life < 60 ? 2 : 3;
                for (int k = 0; k < 8; k++) {
                    uint32_t h = hash4(x, 0x57 + k, z, 0x5750 + k);
                    sign_see_t o;
                    cl[b]++;
                    if (!cave_web(x, z, h, &o)) continue;
                    cw[b]++;
                    bool tangle = o.look & WEB_TANGLE;
                    tang += tangle;
                    if (!tangle) { orb_mouth += zn == CZ_MOUTH; orb_off += zn != CZ_MOUTH; } else tan_mouth += zn == CZ_MOUTH;
                }
            }
        }
        double r[4];
        for (int b = 0; b < 4; b++) r[b] = cl[b] ? 1000.0 * (double)cw[b] / (double)cl[b] : 0;
        printf("webs in caves (%d rooms): per 1000 cells by life: under 12 %.1f (%ld), 12-29 %.1f (%ld), 30-59 %.1f (%ld), 60+ %.1f (%ld); orbs at a mouth %ld, off it %ld; tangles %ld (at a mouth %ld)\n",
               rooms, r[0], cl[0], r[1], cl[1], r[2], cl[2], r[3], cl[3], orb_mouth, orb_off, tang, tan_mouth);
        CHECK(cl[0] >= 200 && cw[0] == 0, "no life, no web (%ld webs in %ld cells where life is under 12)", cw[0], cl[0]);
        CHECK(cl[1] >= 200 && cl[3] >= 200 && r[3] > 1.2 * r[1] && r[3] >= r[2] && r[2] >= r[1], "more life, more webs (%.1f, %.1f, %.1f per 1000 cells)", r[1], r[2], r[3]);
        CHECK(orb_off == 0 && orb_mouth > 0, "an orb only where the sky shows (%ld at a mouth, %ld off it)", orb_mouth, orb_off);
        CHECK(tang > 0 && tan_mouth == 0, "a tangle only from the roost in (%ld, %ld at a mouth)", tang, tan_mouth);
    }

    /* ---- dew: dawn only, never in rain ---- */
    chosen_seed = 4242; start_world(1, MODE_SURVIVAL); S.nights = NIGHTS_NONE;
    float sx, sz, wx, wy, wz;
    int gx, gz;
    if (!web_spot(0, noon, &sx, &sz, &wx, &wy, &wz, &gx, &gz)) { CHECK(0, "a wood with a web to test on"); climate_hold(-1, -1); return; }
    {
        int dewy = 0, late = 0, wet_dew = 0, steps = 48, dawn_n = 0;
        int h13 = night_start() / 13;
        for (int i = 0; i < steps; i++) {
            uint32_t tod = (uint32_t)((uint64_t)LK_DAY_LEN * (uint64_t)i / (uint64_t)steps);
            P.x = sx; P.z = sz; P.y = (float)colh_at((int)floorf(sx), (int)floorf(sz));
            web_settle(tod, 5);
            bool in_dawn = tod < (uint32_t)(3 * h13);
            dawn_n += in_dawn;
            if (webs_dewy()) { if (in_dawn) dewy++; else late++; }
            climate_hold(200, 0);
            web_settle(tod, 5);
            wet_dew += webs_dewy();
            climate_hold(0, 0);
        }
        printf("dew: wet in %d of %d dawn samples, %d of the other %d; in rain %d\n", dewy, dawn_n, late, steps - dawn_n, wet_dew);
        CHECK(dawn_n > 0 && dewy == dawn_n && late == 0, "dew from dawn to about nine only (%d of %d dawn, %d later)", dewy, dawn_n, late);
        CHECK(wet_dew == 0, "no dew in rain (%d)", wet_dew);
    }

    /* ---- a broken web stays gone, then returns ---- */
    {
        sign_see_t o;
        P.x = sx; P.z = sz; P.y = (float)colh_at((int)floorf(sx), (int)floorf(sz));
        M.tod = noon;
        web_settle(noon, 6);
        bool up0 = webs_square(gx, gz, &o);
        webs_nospider = 1;
        webs_break(gx, gz);
        bool gone0 = !webs_square(gx, gz, &o);
        web_adv(WEB_REBUILD / 2);
        bool gone1 = !webs_square(gx, gz, &o);
        web_adv(WEB_REBUILD / 2 - 4);
        bool gone2 = !webs_square(gx, gz, &o);
        web_adv(4 + 32 + 2);
        bool back = webs_square(gx, gz, &o);
        webs_nospider = 0;
        printf("broken web: up %d, gone at once %d, gone half a rebuild on %d, gone just before %d, back after %d (64ths of a day)\n", up0, gone0, gone1, gone2, WEB_REBUILD + 32);
        CHECK(up0 && gone0 && gone1 && gone2, "a broken web stays gone for its rebuild time");
        CHECK(back, "and comes back after (a day and a bit)");
    }

    /* ---- never in the way: the same walk with the web there and with it gone ends in the same place ---- */
    {
        int tried = 0, ok = 0, same = 0, walked = 0;
        double worst = 0, dist = 0;
        for (int skip = 0; skip < 6; skip++) {
            if (!web_spot(skip, noon, &sx, &sz, &wx, &wy, &wz, &gx, &gz)) break;
            float end[2][3];
            int broke = 0;
            for (int run = 0; run < 2; run++) {                      /* 0: web gone first; 1: web there */
                signs_clear();
                P.x = sx; P.z = sz; P.y = (float)colh_at((int)floorf(sx), (int)floorf(sz)); P.vx = P.vy = P.vz = 0;
                P.yaw = atan2f(wz - sz, wx - sx);
                web_settle(noon, 6);
                webs_nospider = 1;
                if (run == 0) webs_break(gx, gz);
                int b0 = webs_broken;
                mobs_clear();
                for (int i = 0; i < 36; i++) { input_t in = {0}; in.ly = 127; M.tod = noon; runner_sim(in); }
                end[run][0] = P.x; end[run][1] = P.y; end[run][2] = P.z;
                if (run == 1) broke = webs_broken - b0;
                webs_nospider = 0;
            }
            tried++;
            float tw = sqrtf((end[0][0] - sx) * (end[0][0] - sx) + (end[0][2] - sz) * (end[0][2] - sz));
            if (tw < 2.5f || !broke) continue;                       /* a trunk in the way, or it did not reach the web */
            ok++;
            float e = fabsf(end[0][0] - end[1][0]) + fabsf(end[0][1] - end[1][1]) + fabsf(end[0][2] - end[1][2]);
            if (e > worst) worst = e;
            dist += tw; walked += broke;
            same += e < 0.01f;
        }
        printf("walking through webs: %d of %d walks reached the web (avg %.1f blocks), %d broke it; ended in the same place %d, worst difference %.3f\n", ok, tried, ok ? dist / ok : 0, walked, same, worst);
        CHECK(ok >= 2 && same == ok, "a web never holds a walker (%d of %d walks ended where they would without it, worst %.3f)", same, ok, worst);
    }
    climate_hold(-1, -1);
}

int main(int argc, char **argv)
{
    spawn_plain_only = true;                               /* this check pins a seed's old start: the plain one, with no tree asked (PLAN 19.8 step 9) */
    runner_init();
    render_exact = true;                      /* (a drawing is the pixels it changes: with shared patches its neighbours move a few levels too) */
    chosen_seed = 4242;
    start_world(1, MODE_CREATIVE);

    /* ---------- world ---------- */
    static const char *const hnames[5] = {"WEASEL", "FOX", "WILDCAT", "WOLF", "BIG CAT"};
    double sc[6] = {0}, so[6] = {0};
    float glo = 1e9f, ghi = 0, hlo = 1e9f, hhi = 0;
    int plan[KP_N] = {0}, hname[5] = {0}, kinds[KP_N][5] = {{0}}, nk = 0, small_met = 0, both = 0;
    for (int z = -6144; z < 6144; z += 96) for (int x = -6144; x < 6144; x += 96) {
        int home = kind_home(x, z), c = home >> 4, open = 15 - (home & 15);
        double lm = 0;
        int n = 0, sm = 0;
        for (int k = 0; k < 16; k++) {
            int g = eco_trait(x, z, EK_GRAZER, hash4(x, z, k, 31)) & 255, t = kind_type(g);
            float kg = kind_kg(g);
            lm += log10(kg); n++;
            if (kg < glo) glo = kg; if (kg > ghi) ghi = kg;
            int p = kind_body(t, g, home), d = (int)floorf(log10f(kg) + 1);
            plan[p]++; kinds[p][d < 0 ? 0 : d > 4 ? 4 : d] = 1;
            int h = eco_trait(x, z, EK_HUNTER, hash4(x, z, k, 37)) & 255;
            float hk = kind_kg(h);
            if (hk < hlo) hlo = hk; if (hk > hhi) hhi = hk;
            const char *nm = kind_called(MOB_FOX, h, home);
            for (int i = 0; i < 5; i++) hname[i] += !strcmp(nm, hnames[i]);
            int pf = kind_body(MOB_FOX, h, home), df = (int)floorf(log10f(hk) + 1);
            plan[pf]++; kinds[pf][df < 0 ? 0 : df > 4 ? 4 : df] = 1;
            sm += (eco_trait(x, z, EK_GRAZER, hash4(x, z, k, 41)) & 256) == 0;
        }
        lm /= n;
        double cs[6] = {1, c, lm, c * lm, c * c, lm * lm}, os[6] = {1, open, lm, open * lm, open * open, lm * lm};
        if (c >= 6 && c <= 9) for (int i = 0; i < 6; i++) so[i] += os[i];   /* openness at a like cold */
        for (int i = 0; i < 6; i++) sc[i] += cs[i];
        small_met += sm; both += 16;
    }
    for (int p = 0; p < KP_N; p++) for (int d = 0; d < 5; d++) nk += kinds[p][d];
    double rc = corr(sc), ro = corr(so);
    printf("world: grazers %.2f to %.0f kg, hunters %.1f to %.0f kg; log mass against cold r = %.2f, against open land (a like cold) r = %.2f; %d kinds (plan by mass decade)\n",
           glo, ghi, hlo, hhi, rc, ro, nk);
    printf("  plans:"); for (int p = 0; p < KP_N; p++) printf(" %s %d", kind_plan_name[p], plan[p]);
    printf("; hunters:"); for (int i = 0; i < 5; i++) printf(" %s %d", hnames[i], hname[i]); printf("\n");
    CHECK(rc > 0.5, "Bergmann: bigger in the cold (r %.2f)", rc);
    CHECK(ro > 0.2, "Jarman-Bell: bigger in open land (r %.2f)", ro);
    CHECK(glo < 1.0f && ghi > 50.0f && hlo < 2.0f && hhi > 21.0f, "masses span the lands (%.2f-%.0f, %.1f-%.0f kg)", glo, ghi, hlo, hhi);
    for (int p = 0; p < KP_N; p++) CHECK(plan[p] > 0, "%s comes up", kind_plan_name[p]);
    for (int i = 0; i < 5; i++) CHECK(hname[i] > 0, "a %s comes up", hnames[i]);
    CHECK(nk >= 12, "many kinds (%d)", nk);

    /* ---------- heads ---------- */
    double small_share = (double)small_met / both;
    printf("heads: the smaller kind met %.0f%% of the time\n", 100 * small_share);
    CHECK(small_share > 0.55, "the smaller kind is met more often (%.0f%%)", 100 * small_share);

    /* ---------- speed, wary, prey, herds ---------- */
    float v1 = kind_speed(MOB_BOAR, gene_of_kg(1)), v10 = kind_speed(MOB_BOAR, gene_of_kg(10)), v60 = kind_speed(MOB_BOAR, gene_of_kg(60)), v500 = kind_speed(MOB_BOAR, gene_of_kg(500));
    printf("speed: 1 kg %.2f, 10 kg %.2f, 60 kg %.2f, 500 kg %.2f (a 30 kg one's 1)\n", v1, v10, v60, v500);
    CHECK(v1 < v10 && v10 < v60 && v500 < v60, "speed rises with mass, then falls (Hirt)");
    float w1 = kind_wary(gene_of_kg(1)), w60 = kind_wary(gene_of_kg(60));
    int f1 = kind_flee(MOB_BUNNY, gene_of_kg(1)), f60 = kind_flee(MOB_BOAR, gene_of_kg(60)), h10 = kind_hp(MOB_BOAR, gene_of_kg(10)), h100 = kind_hp(MOB_BOAR, gene_of_kg(100));
    printf("wary: 1 kg runs at %.1f blocks for %d frames, 60 kg at %.1f for %d; blows 10 kg %d, 100 kg %d\n", w1, f1, w60, f60, h10, h100);
    CHECK(w1 < w60 && f1 < f60 && h10 < h100, "a bigger one runs sooner and longer, and takes more blows");
    bool p1 = kind_takes(gene_of_kg(5), gene_of_kg(2), false), p2 = !kind_takes(gene_of_kg(5), gene_of_kg(4), false),
         p3 = kind_takes(gene_of_kg(5), gene_of_kg(4), true), p4 = kind_takes(gene_of_kg(40), gene_of_kg(60), false);
    printf("prey: 5 kg hunter takes 2 kg %d, not 4 kg %d, a 4 kg one's young %d; 40 kg takes 60 kg %d\n", p1, p2, p3, p4);
    CHECK(p1 && p2 && p3 && p4, "Carbone: a small hunter takes prey under half its mass, a big one its own size");
    int hd = kind_herd(gene_of_kg(60), 7 << 4 | 1), hw = kind_herd(gene_of_kg(60), 7 << 4 | 14), hs = kind_herd(gene_of_kg(2), 7 << 4 | 1);
    printf("herds: 60 kg on dry open land %d, in a wet wood %d; 2 kg on open land %d\n", hd, hw, hs);
    CHECK(hd >= 3 && hw == 1 && hs == 1, "Jarman: big ones of open land in herds");

    float l1, l100, bh;
    kind_size(MOB_BUNNY, gene_of_kg(1.5f), 7 << 4 | 3, &l1, &bh); kind_size(MOB_BOAR, gene_of_kg(100), 7 << 4 | 3, &l100, &bh);
    printf("size: a 1.5 kg one %.2f blocks long, a 100 kg one %.2f\n", l1, l100);
    CHECK(l1 > 0.35f && l1 < 0.5f && l100 > 1.4f && l100 < 1.9f, "as long as their mass (a hare 0.4 m, a red deer 1.6 m)");

    /* ---------- birds, butterflies, fireflies ---------- */
    {
        double bm[6] = {0}, bl[6] = {0}, fl[6] = {0}, wo = 0, ww = 0, wc = 0, wh = 0, lw = 0, lc = 0;
        int nwo = 0, nww = 0, nwc = 0, nwh = 0, nlw = 0, nlc = 0;
        for (int z = -6144; z < 6144; z += 192) for (int x = -6144; x < 6144; x += 192) {
            int home = kind_home(x, z), c = home >> 4, w = home & 15, ts = tree_share(x, z);
            for (int s = 0; s < NSONG; s++) {
                bird_t b;
                bird_body(s, x, z, (unsigned)(x ^ z), &b);
                double lm = log(b.kg), L = (b.r + b.g + b.b) / 3.0;
                if (s == SONG_SWEEP) { double v[6] = {1, c, lm, c * lm, c * c, lm * lm}; for (int i = 0; i < 6; i++) bm[i] += v[i]; }
                if (s == SONG_LARK && c >= 4 && c <= 11) { double v[6] = {1, w, L, w * L, w * w, L * L}; for (int i = 0; i < 6; i++) bl[i] += v[i]; }
                if (c >= 6 && c <= 9) { if (ts >= 24) wo += b.wing, nwo++; else if (ts <= 4) ww += b.wing, nww++; }
                if (ts <= 4) { if (c >= 11) wc += b.wing, nwc++; else if (c <= 4) wh += b.wing, nwh++; }
                if (s == SONG_LARK && w >= 5 && w <= 9) { if (c <= 4) lw += L, nlw++; else if (c >= 7 && c <= 10) lc += L, nlc++; }
            }
            uint8_t rgb[3];
            fly_rgb(0, x, z, rgb);
            double L = (rgb[0] + rgb[1] + rgb[2]) / 3.0, v[6] = {1, c, L, c * L, c * c, L * L};
            for (int i = 0; i < 6; i++) fl[i] += v[i];
        }
        double rb = corr(bm), rl = corr(bl), rf = corr(fl);
        wo /= nwo ? nwo : 1; ww /= nww ? nww : 1; wc /= nwc ? nwc : 1; wh /= nwh ? nwh : 1; lw /= nlw ? nlw : 1; lc /= nlc ? nlc : 1;
        bird_t rob, crow;
        bird_body(SONG_SWEEP, 0, 0, 1, &rob); bird_body(SONG_CROAK, 0, 0, 1, &crow);
        printf("birds: mass against cold r = %.2f; wings open %.1f, wood %.1f (a like cold), open cold %.1f, open warm %.1f; lightness against wet r = %.2f, "
               "warm %.0f, mid %.0f; a robin's way %.2f blocks, a crow's %.2f; butterflies' lightness against cold r = %.2f\n",
               rb, ww, wo, wc, wh, rl, lw, lc, rob.len, crow.len, rf);
        CHECK(rb > 0.5, "Bergmann within a way of life (r %.2f)", rb);
        CHECK(nwo && nww && ww >= wo + 2, "pointed wings in open land (%.1f against %.1f)", ww, wo);
        CHECK(nwc && nwh && wc > wh, "and in the cold (%.1f against %.1f)", wc, wh);
        CHECK(rl < -0.5, "Gloger: darker the wetter (r %.2f)", rl);
        CHECK(nlw && nlc && lw > lc, "lighter the warmer (%.0f against %.0f)", lw, lc);
        CHECK(rob.len > 0.1f && rob.len < 0.16f && crow.len > 0.3f && crow.len < 0.45f, "a robin's size and a crow's (%.2f, %.2f)", rob.len, crow.len);
        CHECK(rf < -0.5, "butterflies darker the colder (r %.2f)", rf);
        int plo = 1 << 30, phi = 0, pw = 0, pc = 0;
        M.day = SEASON_D + SEASON_D / 2;                            /* midsummer, across the lands */
        for (int z = -6144; z < 6144; z += 384) for (int x = -6144; x < 6144; x += 384) {
            int p = glow_period(x, z), t = climate_temp_now(x, z);
            if (t < T_FREEZE + 14 * DEG) continue;                  /* no fireflies under 14 C */
            if (p < plo) plo = p; if (p > phi) phi = p;
            if (t >= T_FREEZE + 19 * DEG) pw = p; else if (t < T_FREEZE + 15 * DEG) pc = p;
        }
        printf("fireflies: %d to %d frames between flashes on a summer evening (a warm land %d, a cool one %d)\n", plo, phi, pw, pc);
        CHECK(plo >= 60 && phi <= 210, "a firefly's period 2-7 s (Photinus)");
        CHECK(pw && pc && pw < pc, "faster in the warm (%d against %d)", pw, pc);
    }

    /* ---------- life: one mass scale and its rates (R2, R3, R4) ---------- */
    {
        double sl[6] = {0}, sd[6] = {0}, sc[6] = {0}, worst = 0;
        for (int m = 0; m < 256; m++) {
            double x = log10(life_kg(m)), l = log10(life_years(life_kg(m), 20, false)), d = log10(life_density(life_kg(m))),
                   c = log10(life_years(life_kg(m), 10, true));
            double vl[6] = {1, x, l, x * l, x * x, l * l}, vd[6] = {1, x, d, x * d, x * x, d * d}, vc[6] = {1, x, c, x * c, x * x, c * c};
            for (int i = 0; i < 6; i++) sl[i] += vl[i], sd[i] += vd[i], sc[i] += vc[i];
        }
        for (int g = 0; g < 256; g++) { double e = fabs(log(life_kg(life_m(kind_kg(g))) / kind_kg(g))); if (e > worst) worst = e; }
#define SLOPE(s) (((s)[0] * (s)[3] - (s)[1] * (s)[2]) / ((s)[0] * (s)[4] - (s)[1] * (s)[1]))
        double bl = SLOPE(sl), bd = SLOPE(sd), bc = SLOPE(sc), step = life_kg(129) / life_kg(128) - 1;
        double q10 = life_pace(1, 25, true) / life_pace(1, 15, true);
        printf("life: %.3g mg to %.0f kg, %.1f%% a step, genes carried within %.1f%%; lifespan ~ M^%.3f (cold-blooded %.3f), density ~ M^%.3f; Q10 %.2f\n",
               life_kg(0) * 1e6, life_kg(255), 100 * step, 100 * (exp(worst) - 1), bl, bc, bd, q10);
        CHECK(fabs(life_kg(0) * 1e6 - 1) < 0.01 && fabs(life_kg(255) - 500) < 1 && step > 0.07 && step < 0.09, "1 mg to 500 kg, about 8%% a step");
        CHECK(exp(worst) - 1 < step / 2 + 0.005, "a gene's mass carried over within half a step (%.1f%%)", 100 * (exp(worst) - 1));
        CHECK(fabs(bl / 0.25 - 1) < 0.1 && fabs(bc / 0.25 - 1) < 0.1, "R2: lifespan ~ M^0.25 within 10%% (%.3f, %.3f)", bl, bc);
        CHECK(fabs(bd / -0.58 - 1) < 0.1, "R3: density ~ M^-0.58 within 10%% (%.3f)", bd);
        CHECK(q10 > 2 && q10 < 3 && life_pace(1, 30, false) == life_pace(1, 0, false), "a cold-blooded one slows with the cold, a warm-blooded one not (Q10 %.2f)", q10);
        float ym = life_years(0.02f, 20, false), yd = life_years(100, 20, false), dd = life_density(60), dm = life_density(0.02f);
        printf("  a mouse lasts %.1f years, a deer %.0f; %.0f deer and %.0f mice to a km^2\n", ym, yd, dd, dm);
        CHECK(ym > 2 && ym < 5 && yd > 15 && yd < 35 && dd > 3 && dd < 30 && dm > 300 && dm < 3000, "a mouse's and a deer's life and numbers");
        int hm = life_hour(0.02f, 20, false), hd = life_hour(60, 20, false), hb = life_hour(300, 20, false),
            hf = life_hour(0.03f, 10, true), hw = life_hour(0.03f, 22, true), hs = life_hour(0.03f, 15, true);
        printf("  hours: mouse %d, deer %d, bison %d; a frog at 10 C %d, 15 C %d, 22 C %d (0 day, 1 dusk, 2 night, 3 rest)\n", hm, hd, hb, hf, hs, hw);
        CHECK(hm == LH_NIGHT && hd == LH_DUSK && hb == LH_DAY && hf == LH_REST && hs == LH_DAY && hw == LH_NIGHT, "when each is out");
        float lo, hi, wlo, whi, plo, phi;
        life_window(6, LM_GROUND, 1, false, &lo, &hi); life_window(6, LM_WATER, 1, false, &wlo, &whi); life_window(40, LM_GROUND, 5, false, &plo, &phi);
        printf("  prey: a 6 kg fox %.3f-%.1f kg, in water %.3f-%.2f kg; a pack of five 40 kg wolves %.2f-%.0f kg\n",
               pow(10, lo), pow(10, hi), pow(10, wlo), pow(10, whi), pow(10, plo), pow(10, phi));
        CHECK(pow(10, lo) < 0.03 && pow(10, hi) > 1 && pow(10, hi) < 2.5, "R4: a fox eats 0.03-1 kg and a little more");
        CHECK(whi < hi - 0.4f && whi > hi - 0.6f, "R4: wider apart in water");
        CHECK(pow(10, phi) >= 40, "R4: a pack takes prey its own size");
    }

    small_read(argc > 1 ? argv[1] : NULL);
    tiny_found(argc > 1 ? argv[1] : NULL, 0);
    cave_found(argc > 1 ? argv[1] : NULL);
    web_found(argc > 1 ? argv[1] : NULL);
    webs_model();
    if (argc > 1) lineup(argv[1]);
    tiny_found(argc > 1 ? argv[1] : NULL, 1);
    printf("fauna: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
