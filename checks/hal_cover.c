/*
 * hal_cover.c - the album's cover (ALBUM.md), drawn from the game's own art: its block textures, its sky's
 * colours by the hour, its sun, moon, stars and falling star, its logo's block letters and tones.
 *
 * The picture is the album's idea. The ground is the theme: 16 block columns, one per eighth of
 * E G A G | E D C, each as high as its note (THEME_IDX) and as many columns wide as the note is long, so the
 * hill is the melody and spans the cover exactly. Time runs left to right as on a score: day over the rising
 * notes, dusk over the long A at the top, night over the way back down to C (home), with the moon, the stars
 * and a star falling toward it. The same five notes in two lights, as the album is.
 *
 * The game draws in RGB565 on a small screen; the cover is 16x as large, where 565's steps would show as
 * stripes, so the light here is worked out in 8 bits a channel by the game's own formulas.
 *
 * usage: ./cover out.ppm   (256 x 256 game pixels, each 16 x 16: 4096 x 4096)
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/mc/mc.h"

#define N   256          /* the canvas, in game pixels */
#define UP  16           /* each one this many pixels in the file */
#define BS  16           /* a block: its 8 x 8 texture at 2x */
#define HY  (N - 2 * BS) /* the horizon: the lowest ground, two blocks deep */

uint32_t hal_time_us(void) { return 0; }   /* nothing runs: the game is linked for its art */
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

void kit_logo_tones(uint16_t t[3]);   /* kit.h: the logo's lit top, face and side */

typedef struct { float r, g, b; } rgb_t;
static rgb_t img[N][N];

static rgb_t of565(uint16_t c) { return (rgb_t){(float)((c >> 11) * 255 / 31), (float)(((c >> 5) & 63) * 255 / 63), (float)((c & 31) * 255 / 31)}; }
static rgb_t mix(rgb_t a, rgb_t b, float t) { return (rgb_t){a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float smooth(float e0, float e1, float x) { float t = clampf((x - e0) / (e1 - e0), 0, 1); return t * t * (3 - 2 * t); }

/* How far into the night column x is: 0 (day) over the rising notes, 1 (night) over the descent. */
static float night_of(float x) { return smooth(40, 200, x); }

/* The hour's one sky colour (update_sky, mc.c), dl 16 day .. 0 night, dusk's orange between. */
static rgb_t sky_hour(float dl)
{
    rgb_t c = {12 + (120 - 12) * dl / 16, 16 + (170 - 16) * dl / 16, 40 + (240 - 40) * dl / 16};
    float dusk = dl > 0 && dl < 16 ? 8 - fabsf(dl - 8) : 0;
    return mix(c, (rgb_t){235, 130, 80}, dusk / 12);
}

/* The sky at (x, y), as sky_rows (render.c) shades it: the zenith deeper and bluer, the horizon paler and warmer. */
static rgb_t sky_px_at(float x, float y)
{
    rgb_t c = sky_hour(16 * (1 - night_of(x)));
    rgb_t z = {c.r * 140 / 256, c.g * 180 / 256, c.b};
    rgb_t h = {clampf(c.r * 372 / 256 + 6, 0, 255), clampf(c.g * 320 / 256 + 6, 0, 255), clampf(c.b * 277 / 256 + 6, 0, 255)};
    float t = y >= HY ? 0 : (HY - y) / HY;
    return mix(h, z, t * (2 - t));                         /* render.c's ease out: most of the change low */
}

/* The theme, an eighth at a time: its scale step (THEME_IDX {2,3,4,3,2,1,0}, lengths {2,2,3,1,2,2,4}). */
static const int step8[16] = {2, 2, 3, 3, 4, 4, 4, 3, 2, 2, 1, 1, 0, 0, 0, 0};

/* A texel by day (full light) and by night (render.c color(): light 13 of 32, then the night's blue, moon_add). */
static rgb_t texel(int b, int u, int v, float night)
{
    uint16_t c = TEX(b)[0][v][u];
    uint16_t n = (uint16_t)(scale565(c, 13) + RGB565(0, 7, 20));
    return mix(of565(c), of565(n), night);
}

static void add_glow(float cx, float cy, float rad, rgb_t c, float a)   /* light round a disc, over the sky */
{
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy, d = sqrtf(dx * dx + dy * dy) / rad;
            if (d >= 1) continue;
            img[y][x] = mix(img[y][x], c, a * (1 - d) * (1 - d));
        }
}

static bool in_disc(int x, int y, float cx, float cy, float r)
{
    float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy;
    return dx * dx + dy * dy <= r * r;
}

static uint32_t hsh(uint32_t h) { h ^= h >> 13; h *= 1274126177u; h ^= h >> 16; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; return h; }

static void lift(const uint16_t *fb, int w, int h, uint16_t key, int ox, int oy)   /* a drawn screen's ink onto the cover */
{
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint16_t c = fb[y * SCREEN_W + x];
            if (c != key && ox + x >= 0 && ox + x < N && oy + y >= 0 && oy + y < N) img[oy + y][ox + x] = of565(c);
        }
}

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "cover.ppm";
    runner_init();
    render_init();
    render_season(0);                                  /* spring: the year's first light */

    /* the sky */
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) img[y][x] = sky_px_at((float)x + 0.5f, (float)y + 0.5f);

    /* the sun over the first notes (sky.c's pale disc); the moon over the last, a crescent (its colour, 236 236 214) */
    const float sx = 38, sy = 108, mx = 206, my = 104;
    add_glow(sx, sy, 46, (rgb_t){255, 244, 210}, 0.55f);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++)
            if (in_disc(x, y, sx, sy, 8.5f)) img[y][x] = (rgb_t){255, 250, 225};
    add_glow(mx, my, 30, (rgb_t){190, 205, 240}, 0.22f);

    /* the stars (sky.c: none by day, the bright ones first at dusk, all of them in the dark) */
    for (int k = 0; k < 700; k++) {
        uint32_t h = hsh((uint32_t)k * 2654435761u ^ 0x5A17u);
        int x = (int)(h % N), y = (int)((h >> 8) % (HY - 6));
        bool bright = (h >> 20 & 7) == 0;
        float nt = night_of((float)x), need = bright ? 0.35f : 0.6f + (float)(h >> 24 & 63) / 160;
        if (nt < need || in_disc(x, y, mx, my, 14)) continue;
        float a = clampf((nt - need) * 4, 0, 1) * (bright ? 0.95f : 0.55f);
        img[y][x] = mix(img[y][x], bright ? (rgb_t){255, 255, 245} : (rgb_t){200, 210, 235}, a);
    }

    for (int y = 0; y < N; y++)                        /* the moon over its glow and the stars */
        for (int x = 0; x < N; x++)
            if (in_disc(x, y, mx, my, 9) && !in_disc(x, y, mx + 4.5f, my - 2.5f, 8)) img[y][x] = (rgb_t){236, 236, 214};

    /* the falling star (track 11): a bright head, its tail fading behind, coming down toward home */
    const float fx0 = 150, fy0 = 120, fx1 = 186, fy1 = 142;
    for (int k = 0; k <= 48; k++) {
        float t = (float)k / 48;
        int ix = (int)(fx0 + (fx1 - fx0) * t), iy = (int)(fy0 + (fy1 - fy0) * t);
        img[iy][ix] = mix(img[iy][ix], (rgb_t){255, 255, 245}, t * t * 0.9f);
    }
    add_glow(fx1 + 1, fy1 + 1, 5, (rgb_t){255, 255, 245}, 0.5f);
    for (int k = 0; k < 4; k++) img[(int)fy1 + k / 2][(int)fx1 + k % 2] = (rgb_t){255, 255, 250};

    /* the ground: the theme's columns, grass over dirt over stone, lit by the hour above them */
    for (int i = 0; i < 16; i++) {
        int top = HY - step8[i] * BS;
        for (int y = top; y < N; y++)
            for (int x = i * BS; x < (i + 1) * BS; x++) {
                int b = y < top + BS ? GRASS : y >= N - BS ? STONE : DIRT, v = 7 - (y - top) % BS / 2, u = (x - i * BS) / 2;
                img[y][x] = texel(b, u, v, night_of((float)x + 0.5f));
            }
    }

    /* the logo: the game's block letters in its tones (kit_logo), drawn on a screen and lifted onto the cover */
    static uint16_t fb[SCREEN_W * SCREEN_H];
    const uint16_t key = RGB565(255, 0, 255);
    uint16_t tone[3];
    kit_logo_tones(tone);
    const char *name = "BLOCK GAME", *sub = "THE WORLD";
    int sc = 4, w = ui_text_w(name, sc) + sc * 3 / 4;
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) fb[i] = key;
    ui_text_3d(fb, 0, 0, name, sc, tone[0], tone[1], tone[2]);
    lift(fb, w + 2, 9 * sc, key, (N - w) / 2, 26);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) fb[i] = key;
    ui_text(fb, 0, 0, sub, tone[0], 2);
    lift(fb, ui_text_w(sub, 2) + 2, 14, key, (N - ui_text_w(sub, 2)) / 2, 26 + 7 * sc + 8);

    FILE *f = fopen(out, "wb");
    if (!f) { perror(out); return 1; }
    fprintf(f, "P6\n%d %d\n255\n", N * UP, N * UP);
    static uint8_t row[N * UP][3];
    for (int y = 0; y < N; y++) {
        for (int x = 0; x < N * UP; x++) {
            rgb_t c = img[y][x / UP];
            row[x][0] = (uint8_t)clampf(c.r + 0.5f, 0, 255); row[x][1] = (uint8_t)clampf(c.g + 0.5f, 0, 255); row[x][2] = (uint8_t)clampf(c.b + 0.5f, 0, 255);
        }
        for (int k = 0; k < UP; k++) fwrite(row, 3, (size_t)N * UP, f);
    }
    fclose(f);
    printf("cover: %s, %d x %d\n", out, N * UP, N * UP);
    return 0;
}
