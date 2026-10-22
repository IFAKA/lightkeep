/* hal_tiles.c - build/tiles [FILE.ppm [SEASON]]: every grown tile (grow.c) two by two, so its wrap shows, in each land's
   look (columns: as grown, dry, cold, wet) and in that season (0 spring .. 3 winter; default summer), lit as a top.
   It also checks that each tile shows what grew it (exit 1 on a failure); each check fails with its cause switched off:
   rock's bedding planes and joints, moss only in wet rock's cracks and lichen on its lips (not on a share of the
   palette), sand's ripples across the wind (none without the hopping grains), bark's fissures running on up the trunk,
   a dry land's grass more cured and bare than a wet land's; the leaf tile's gaps, which the drawing sees through, in every
   season. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"
#include "../games/lightkeep/render_int.h"
extern uint16_t look_po[LOOK_ROWS][4];
void render_season(int s);
uint32_t hal_time_us(void) { return 0; }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static int lum(uint16_t c) { return (((c >> 11) << 3) * 77 + (((c >> 5) & 63) << 2) * 150 + ((c & 31) << 3) * 29) >> 8; }
/* texel i of block b's tile in mode m, coloured in look lv */
static uint16_t tx(int b, int m, int lv, int i)
{
    int row = look_row[b] - 1, po = row < 0 ? tex_off[b - 1] : look_po[row][lv];
    return tex_pal[po + (&tex[grown_tile(b, m)][0][0][0])[i]];
}
static int mean_lum(int b, int m) { int s = 0; for (int i = 0; i < 256; i++) s += lum(tx(b, m, 0, i)); return s / 256; }

static void check_tiles(void)
{
    {   /* rock: bedding planes (rows mostly dark), joints across the beds between them */
        int ml = mean_lum(STONE, G_BEDS), planes = 0, joints = 0;
        for (int v = 0; v < 16; v++) {
            int d = 0;
            for (int x = 0; x < 16; x++) d += lum(tx(STONE, G_BEDS, 0, v * 16 + x)) < ml * 4 / 5;
            if (d >= 6) planes++;
            else joints += d;
        }
        printf("stone: %d bedding planes, %d joint texels\n", planes, joints);
        CHECK(planes >= 2 && planes <= 5, "stone: 2-5 bedding planes in a block (beds 3-6 texels thick): %d", planes);
        CHECK(joints >= 8, "stone: joints cross the beds: %d texels", joints);
    }
    {   /* wet rock's moss in its cracks, cold rock's lichen on its lips: by where the texel is, not by palette index */
        int sh[256], ord[256], moss = 0, mossc = 0, lich = 0, lichl = 0;
        for (int i = 0; i < 256; i++) sh[i] = lum(tx(STONE, G_BEDS, 0, i));
        for (int i = 0; i < 256; i++) { ord[i] = 0; for (int j = 0; j < 256; j++) ord[i] += sh[j] < sh[i]; }   /* rank */
        for (int i = 0; i < 256; i++) {
            uint16_t w = tx(STONE, G_BEDS, 3, i), k = tx(STONE, G_BEDS, 2, i);
            int gw = ((w >> 5) & 63) << 2, rw = (w >> 11) << 3;   /* moss: green over red and blue */
            if (gw > rw + 20 && gw > ((w & 31) << 3) + 20) { moss++; mossc += ord[i] < 256 * 30 / 100; }
            if (lum(k) > sh[i] + 15) { lich++; lichl += ord[i] >= 256 * 60 / 100; }
        }
        printf("stone: moss %d texels (%d in the darkest 30%%), lichen %d (%d in the brightest 40%%)\n", moss, mossc, lich, lichl);
        CHECK(moss >= 10 && mossc * 10 >= moss * 9, "wet stone: moss in the cracks (%d of %d)", mossc, moss);
        CHECK(lich >= 4 && lichl * 10 >= lich * 9, "cold stone: lichen on the lit lips (%d of %d)", lichl, lich);
    }
    {   /* sand: ripples across the wind (+v): along v the light repeats at a ripple's length */
        float r[9] = {0}, var = 0;
        for (int x = 0; x < 16; x++) {
            int l[16], m = 0;
            for (int v = 0; v < 16; v++) m += l[v] = lum(tx(SAND, G_ROWS, 0, v * 16 + x));
            m /= 16;
            for (int v = 0; v < 16; v++) {
                var += (float)(l[v] - m) * (l[v] - m);
                for (int lag = 1; lag <= 8; lag++) r[lag] += (float)(l[v] - m) * (l[(v + lag) & 15] - m);
            }
        }
        float best = -1, worst = 1;
        int at = 0;
        for (int lag = 1; lag <= 8; lag++) {
            r[lag] /= var;
            if (lag >= 3 && r[lag] > best) { best = r[lag]; at = lag; }
            if (r[lag] < worst) worst = r[lag];
        }
        printf("sand: ripple length %d texels (correlation %.2f), troughs against crests %.2f\n", at, best, worst);
        CHECK(best >= 0.35f && worst <= -0.25f, "sand: ripples along the wind (correlation %.2f at %d, %.2f)", best, at, worst);
    }
    {   /* bark: a fissure goes on up the trunk (a dark texel has one above it, a texel either side at most) */
        int ml = mean_lum(LOG, G_BARK), dark = 0, on = 0;
        for (int v = 0; v < 16; v++)
            for (int x = 0; x < 16; x++) {
                if (lum(tx(LOG, G_BARK, 0, v * 16 + x)) >= ml * 4 / 5) continue;
                dark++;
                for (int d = -1; d <= 1; d++)
                    if (lum(tx(LOG, G_BARK, 0, ((v + 1) & 15) * 16 + ((x + d) & 15))) < ml * 4 / 5) { on++; break; }
            }
        printf("bark: %d fissure texels, %d go on up\n", dark, on);
        CHECK(dark >= 24 && on * 100 >= dark * 85, "bark: fissures run up the trunk (%d of %d)", on, dark);
    }
    {   /* grass: a dry land's more cured and bare (not green) than a wet land's */
        int n[4] = {0};
        for (int lv = 1; lv < 4; lv += 2)
            for (int i = 0; i < 256; i++) {
                uint16_t c = tx(GRASS, G_FREE, lv, i);
                n[lv] += (((c >> 5) & 63) << 2) < ((c >> 11) << 3) + 12;
            }
        printf("grass: not green, dry %d, wet %d of 256\n", n[1], n[3]);
        CHECK(n[1] >= n[3] + 20, "grass: dry land's more cured and bare than wet land's (%d, %d)", n[1], n[3]);
    }
    for (int s = 0; s < 4; s++) {   /* leaves: the gaps between them, seen through (render.c leaf_hole), known in every season */
        render_season(s);
        int g = 0;
        for (int i = 0; i < 256; i++) g += tex[LEAVES - 1][0][0][i] == leaf_gap;
        printf("leaves: season %d, %d of 256 texels a gap\n", s, g);
        CHECK(leaf_gap != 0xFF && g >= 26 && g <= 90, "leaves: season %d, a gap on 10-35%% of the tile (%d of 256)", s, g);
    }
    render_season(SUMMER);
}

int main(int argc, char **argv)
{
    static const int tb[] = {GRASS, GRASS, DIRT, STONE, SAND, GRAVEL, BEDROCK, LEAVES, LOG, LOG};
    static const int tm[] = {G_FREE, G_SIDE, G_FREE, G_BEDS, G_ROWS, G_FREE, G_FREE, G_FREE, G_BARK, G_RING};
    enum { N = sizeof tb / sizeof tb[0], S = 4, T = 32 * S, W = 4 * T + 5 * 4, H = N * T + (N + 1) * 4 };
    tex_init();
    check_tiles();
    printf("tiles: %d checks, %d failed  (%s)\n", checks, fails, fails ? "FAIL" : "PASS");
    if (argc < 2) return fails != 0;
    uint8_t *img = calloc(W * H, 3);
    if (argc > 2) render_season(atoi(argv[2]));
    for (int k = 0; k < N; k++) {
        int b = tb[k], row = look_row[b] - 1;
        const uint8_t *t = &tex[grown_tile(b, tm[k])][0][0][0];
        for (int lv = 0; lv < 4; lv++) {
            int po = row < 0 ? tex_off[b - 1] : look_po[row][lv], ox = 4 + lv * (T + 4), oy = 4 + k * (T + 4);
            for (int y = 0; y < T; y++)
                for (int x = 0; x < T; x++) {
                    uint16_t c = tex_pal[po + t[(15 - (y / S & 15)) * 16 + (x / S & 15)]];
                    uint8_t *p = &img[((oy + y) * W + ox + x) * 3];
                    p[0] = (uint8_t)((c >> 11) << 3); p[1] = (uint8_t)(((c >> 5) & 63) << 2); p[2] = (uint8_t)((c & 31) << 3);
                }
        }
    }
    FILE *f = fopen(argv[1], "wb");
    if (!f) return 1;
    fprintf(f, "P6\n%d %d\n255\n", W, H); fwrite(img, 3, W * H, f); fclose(f);
    printf("tiles: %d grown tiles, 4 looks -> %s\n", N, argv[1]);
    return fails != 0;
}
