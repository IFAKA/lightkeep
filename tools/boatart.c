/* boatart.c - the pictures the boat is drawn from, ray-cast from the hull's boxes; writes src/boat_art.h.
 *   cc -O2 tools/boatart.c -lm -o build/boatart && build/boatart [preview.ppm]
 * Outside (a friend's, or yours left on the water): 8 directions x 2 strokes, small sprites.
 * Inside (you in it): one flat picture per stroke, laid under your eye (see below). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { float f0, f1, s0, s1, h0, h1; int wood; } box_t;   /* along, across, up; wood 1 darker, 2 an oar */
static box_t box[64]; static int nbox;
static void add(float f0, float f1, float s0, float s1, float h0, float h1, int wood) { box[nbox++] = (box_t){f0, f1, s0, s1, h0, h1, wood}; }
static void hull(float stroke)
{
    nbox = 0;
    add(-0.90f, 1.90f, -0.55f, 0.55f, 0.02f, 0.10f, 1);
    add(-0.90f, 1.90f, -0.70f, -0.55f, 0.02f, 0.36f, 0); add(-0.90f, 1.90f, 0.55f, 0.70f, 0.02f, 0.36f, 0);
    add(1.90f, 2.04f, -0.70f, 0.70f, 0.02f, 0.38f, 0); add(-1.07f, -0.90f, -0.70f, 0.70f, 0.02f, 0.46f, 0);
    float sw = sinf(stroke), dip = cosf(stroke);
    for (int side = -1; side <= 1; side += 2) {   /* a shaft from the hand to a blade at the water, as a chain of small cubes */
        float a[3] = {1.05f - 0.22f * sw, side * 0.40f, 0.60f}, e[3] = {1.90f + 0.55f * sw, side * 1.30f, 0.08f + 0.20f * (dip > 0 ? dip : 0)};
        for (int i = 0; i < 24; i++) {
            float t = (i + 0.5f) / 24, r = t > 0.72f ? 0.10f : 0.045f, th = t > 0.72f ? 0.03f : 0.045f;
            float f = a[0] + (e[0] - a[0]) * t, s = a[1] + (e[1] - a[1]) * t, h = a[2] + (e[2] - a[2]) * t;
            add(f - r, f + r, s - 0.04f, s + 0.04f, h - th, h + th, 2);
        }
    }
}
/* the light a point of the hull takes, in 256ths of the plank's colour (0: nothing hit) */
static int cast(const float o[3], const float d[3])
{
    float best = 1e9f; int bax = 0, bw = 0, hit = 0;
    for (int b = 0; b < nbox; b++) {
        const float *lim = &box[b].f0; float t0 = -1e9f, t1 = 1e9f; int ax = 0;
        for (int a = 0; a < 3; a++) {
            float u = (lim[2 * a] - o[a]) / d[a], v = (lim[2 * a + 1] - o[a]) / d[a];
            if (u > v) { float w = u; u = v; v = w; }
            if (u > t0) { t0 = u; ax = a; }
            if (v < t1) t1 = v;
        }
        if (t0 <= t1 && t0 > 0.08f && t0 < best) { best = t0; bax = ax; bw = box[b].wood; hit = b; }
    }
    if (best > 1e8f) return 0;
    float p[3]; for (int a = 0; a < 3; a++) p[a] = o[a] + d[a] * best;
    int top = bax == 2 && d[2] < 0, tone = bax == 0 ? 24 : bax == 1 ? 28 : top ? 32 : 10;
    if (bw == 2) return top ? 212 : bax == 1 ? 181 : 152;
    /* the plank's texels as the world's (render_tex.c), 8 a block from the box's own corner: along the grain u, across v */
    const float *lim = &box[hit].f0;
    int across = bax == 2 ? 1 : 2, along = bax == 0 ? 1 : 0;
    int v = (int)floorf((p[across] - lim[2 * across]) * 8 + (top ? 0 : 1.2f)) & 7, u = (int)floorf((p[along] - lim[2 * along]) * 8) & 7;
    int grain = v % 4 == 3 ? 180 : 228 + (int)(((unsigned)(u * 73856093) ^ (unsigned)(v * 19349663)) >> 7 & 15);
    return grain * tone / 32 * (bw == 1 ? 3 : 4) / 4;
}
/* the shades kept */
static const int shade[] = {0, 55, 72, 101, 118, 135, 152, 160, 172, 181, 201, 212, 228, 240};
#define NSH (int)(sizeof shade / sizeof *shade)
static int code(int k) { if (!k) return 0; int best = 1; for (int i = 2; i < NSH; i++) if (abs(shade[i] - k) < abs(shade[best] - k)) best = i; return best; }

/* a sprite holds 7 colours, so the outside pictures have their own */
static const int far[7] = {64, 101, 135, 160, 181, 212, 240};
static int far_code(int k) { if (!k) return 0; int best = 0; for (int i = 1; i < 7; i++) if (abs(far[i] - k) < abs(far[best] - k)) best = i; return best + 1; }

#define OW 48
#define OH 28
#define OSW 3.6f
/* Inside: you never move in the boat, so what you see is one flat picture of (forward, sideways) per unit below your eye; the game
 * lays it under you like a floor, exact at every turn and look. Half is kept (the hull and both oars mirror). 4 bits a texel.
 * The strokes share most of it, so it is kept as TS x TS tiles, each different one once, and a map of tile numbers a stroke.
 * Both run sideways first, as a screen row crosses the boat you face along: neighbour pixels are neighbour bytes of flash. */
#define TW 640
#define TH 192
#define TRES 128
#define TF0 (-2.0f)
#define IN_STR 6
#ifndef TS
#define TS 16
#endif
static uint8_t tile[IN_STR * TH * TW / (TS * TS) + 1][TS * TS / 2]; static int ntile = 1;   /* tile 0 is empty */
static uint16_t map[IN_STR][TW / TS][TH / TS];
int main(int argc, char **argv)
{
    FILE *f = fopen("src/boat_art.h", "w");
    if (!f) return 1;
    fprintf(f, "/* made by tools/boatart.c from the hull's boxes; do not edit */\n#define BOAT_W %d\n#define BOAT_H %d\n#define BOAT_SW %.1ff\n#define BOAT_SH %.3ff\n", OW, OH, OSW, OSW * OH / OW);
    fprintf(f, "#define BOAT_NC %d\nstatic const uint8_t boat_shade[BOAT_NC] = {", NSH - 1);
    for (int i = 1; i < NSH; i++) fprintf(f, "%d,", shade[i]);
    fprintf(f, "};\nstatic const uint8_t boat_far[7] = {");
    for (int i = 0; i < 7; i++) fprintf(f, "%d,", far[i]);
    fprintf(f, "};\nstatic const uint8_t boat_art[16][BOAT_W * BOAT_H] = {   /* [stroke * 8 + direction]; texel i + 1: boat_far[i] */\n");
    const float el = 24 * 3.14159265f / 180, ce = cosf(el), se = sinf(el);
    for (int s = 0; s < 2; s++) {
        hull(s ? 1.0f : -1.0f);
        for (int k = 0; k < 8; k++) {
            float a = k * 3.14159265f / 4 + 1e-4f, ca = cosf(a), sa = sinf(a);
            fprintf(f, "    {");
            for (int j = 0; j < OH; j++) for (int i = 0; i < OW; i++) {
                float x = ((i + 0.5f) / OW - 0.5f) * OSW, y = (0.5f - (j + 0.5f) / OH) * OSW * OH / OW;
                float wf = y * se - 10 * ce, wr = x, wh = y * ce + 10 * se + 0.2f;
                float o[3] = {wf * ca + wr * sa + 0.48f, -wf * sa + wr * ca, wh}, d[3] = {ce * ca, -ce * sa, -se};
                fprintf(f, "%d,", far_code(cast(o, d)));
            }
            fprintf(f, "},\n");
        }
    }
    fprintf(f, "};\n");
    fprintf(f, "#define BOAT_TW %d\n#define BOAT_TH %d\n#define BOAT_TRES %d\n#define BOAT_TF0 (%.1ff)\n#define BOAT_STR %d\n", TW, TH, TRES, TF0, IN_STR);
    for (int s = 0; s < IN_STR; s++) {
        hull(s * 2 * 3.14159265f / IN_STR);
        for (int j = 0; j < TH; j += TS) for (int i = 0; i < TW; i += TS) {
            uint8_t *t = tile[ntile]; int n = 0;
            for (int k = 0; k < TS * TS; k++) {
                float o[3] = {0, 0, 1.10f}, d[3] = {TF0 + (i + k / TS + 0.5f) / TRES, (j + k % TS + 0.5f) / TRES, -1.0f};
                t[k / 2] |= (uint8_t)(code(cast(o, d)) << (k & 1) * 4);
            }
            for (; memcmp(tile[n], t, sizeof *tile); n++) ;
            if (n == ntile) ntile++; else memset(t, 0, sizeof *tile);
            map[s][i / TS][j / TS] = (uint16_t)n;
        }
    }
    fprintf(f, "#define BOAT_TILE %d\nstatic const uint16_t boat_map[BOAT_STR][BOAT_TW / BOAT_TILE * (BOAT_TH / BOAT_TILE)] = {   /* [stroke][forward][sideways]: the tile there */\n", TS);
    for (int s = 0; s < IN_STR; s++) {
        fprintf(f, "{");
        for (int i = 0; i < TW / TS; i++) for (int j = 0; j < TH / TS; j++) fprintf(f, "%d,%s", map[s][i][j], j == TH / TS - 1 ? "\n" : "");
        fprintf(f, "},\n");
    }
    fprintf(f, "};\nstatic const uint8_t boat_tile[%d][BOAT_TILE * BOAT_TILE / 2] = {   /* tile 0 is empty; two texels a byte; low half first; 0 nothing */\n", ntile);
    for (int n = 0; n < ntile; n++) { fprintf(f, "{"); for (int k = 0; k < TS * TS / 2; k++) fprintf(f, "%d,", tile[n][k]); fprintf(f, "},\n"); }
    fprintf(f, "};\n");
    fclose(f);
    printf("%d KB of flash\n", (ntile * TS * TS / 2 + (int)sizeof map + 16 * OW * OH) / 1024);
    (void)argc; (void)argv;
    return 0;
}
