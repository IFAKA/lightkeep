/*
 * hal_cover.c - the album's cover (ALBUM.md): a scene staged in a world of the game and drawn by its own 3D
 * renderer at its own resolution (a ray per 2 x 2 pixels, as on the console), with the album's name in the
 * logo's block letters and tones. (One ray a pixel does not work: the sky's tables keep rows in 7 bits, enough
 * for the console's 120 rows.) The view distance is longer than the console's, so the ridge is not in the fog.
 *
 * The scene is the album. A ridge on a meadow is the theme: 16 columns, one per eighth of E G A G | E D C, each
 * as high as its note and as many columns wide as the note is long, so its steps are the melody. The player
 * stands on the top, the long A, beside a torch, facing the moon as it rises; the first stars are out and the
 * last of the dusk is on the horizon; a second torch lights the way down. The end of a day in the game: Until
 * Tomorrow. The sky, the moon, the stars, the fog and the light are the game's, at the hour it is set to.
 *
 * usage: build/cover out.ppm   (the view's middle 240 x 240, each pixel 17 x 17: 4080 x 4080)
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

#define SQ  SCREEN_H     /* the square: the view's middle */
#define UP  17           /* each pixel this many in the file (4080: distributors want 3000 or more) */

uint32_t hal_time_us(void) { return 0; }   /* nothing runs: the game is linked for its world and its renderer */
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

void kit_logo_tones(uint16_t t[3]);   /* kit.h: the logo's lit top, face and side */

/* The theme, an eighth at a time: its scale step (THEME_IDX {2,3,4,3,2,1,0}, lengths {2,2,3,1,2,2,4}). */
static const int step8[16] = {2, 2, 3, 3, 4, 4, 4, 3, 2, 2, 1, 1, 0, 0, 0, 0};

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "cover.ppm";
    runner_init();
    game_init();
    render_season(0);                                  /* spring */
    world_reset(1);
    float sx, sy, sz;
    world_spawn(&sx, &sy, &sz);
    P.x = sx; P.y = sy; P.z = sz;
    in_world = true;
    world_load(P.x, P.z);
    mobs_clear();

    /* the meadow, flat, and on it the ridge: column i of the theme at z0 + i, 7 blocks deep in x */
    int x0 = ffloor(sx), z0 = ffloor(sz) - 8, base = height_at(x0, z0 + 8);
    for (int x = x0 - 30; x <= x0 + 44; x++)
        for (int z = z0 - 22; z <= z0 + 38; z++)
            for (int y = base - 3; y <= base + 24; y++) {
                int i = z - z0, top = base;
                if (i >= 0 && i < 16 && x >= x0 - 3 && x <= x0 + 3) top = base + step8[i];
                int b = y > top ? AIR : y == top ? GRASS : DIRT;
                if (get(x, y, z) != b && !set_block(x, y, z, b)) { printf("cover: the edit at %d %d %d failed\n", x, y, z); return 1; }
            }
    /* on the top (the long A): the player and a torch; flowers on the way up and down */
    int py = base + 4 + 1;
    set_block(x0 - 2, py, z0 + 6, TORCH);
    set_block(x0 - 6, base + 1, z0 + 7, TORCH);                          /* and one at its foot, lighting the steps */
    static const struct { int i, dx, b; } fl[] = {
        {1, -2, FLOWER_Y}, {2, 1, FLOWER_W}, {7, -1, FLOWER_B}, {9, 2, FLOWER_R}, {11, -2, FLOWER_Y}, {14, -1, FLOWER_W},
        {-3, -6, FLOWER_B}, {18, -5, FLOWER_R}, {-5, -10, FLOWER_Y}, {20, -12, FLOWER_W},
    };
    for (size_t k = 0; k < sizeof fl / sizeof fl[0]; k++) {
        int i = fl[k].i, top = i >= 0 && i < 16 && fl[k].dx >= -3 && fl[k].dx <= 3 ? base + step8[i] : base;
        set_block(x0 + fl[k].dx, top + 1, z0 + i, fl[k].b);
    }

    /* the hour: just after sunset, the moon up over the horizon, the bright stars out */
    int rise = LK_DAY_LEN / 25;
    M.tod = (uint32_t)(night_start() + rise * 85 / 100);
    update_sky();

    eye_t e;
    memset(&e, 0, sizeof e);
    e.x = (float)x0 - 15; e.y = (float)base + 3.5f; e.z = (float)z0 + 2.0f;
    e.yaw = 0.20f; e.pitch = 0.20f; e.th = 0.75f;
    e.me = true; e.mx = (float)x0 + 0.5f; e.my = (float)py; e.mz = (float)z0 + 5.0f; e.myaw = 0.25f; e.hat = 0;
    eye_over = &e;

    static uint16_t fb[SCREEN_W * SCREEN_H];
    render_frame(true);
    cam_setup();
    render_rows(fb, 0, SCREEN_H);

    /* the game's name, small, over the album's, two lines, in the logo's block letters over the sky */
    uint16_t tone[3];
    kit_logo_tones(tone);
    const int x_off = (SCREEN_W - SQ) / 2, sc = 4, gs = 2;
    int gw = ui_text_w(GAME_TITLE, gs) + gs * 3 / 4;
    ui_text_3d(fb, x_off + (SQ - gw) / 2, 10, GAME_TITLE, gs, tone[0], tone[1], tone[2]);
    const char *line[2] = {"UNTIL", "TOMORROW"};
    for (int k = 0; k < 2; k++) {
        int w = ui_text_w(line[k], sc) + sc * 3 / 4;
        ui_text_3d(fb, x_off + (SQ - w) / 2, 26 + k * 8 * sc, line[k], sc, tone[0], tone[1], tone[2]);
    }

    FILE *f = fopen(out, "wb");
    if (!f) { perror(out); return 1; }
    fprintf(f, "P6\n%d %d\n255\n", SQ * UP, SQ * UP);
    static uint8_t row[SQ * UP][3];
    for (int y = 0; y < SQ; y++) {
        for (int x = 0; x < SQ * UP; x++) {
            uint16_t c = fb[y * SCREEN_W + x_off + x / UP];
            row[x][0] = (uint8_t)((c >> 11) * 255 / 31); row[x][1] = (uint8_t)(((c >> 5) & 63) * 255 / 63); row[x][2] = (uint8_t)((c & 31) * 255 / 31);
        }
        for (int k = 0; k < UP; k++) fwrite(row, 3, (size_t)SQ * UP, f);
    }
    fclose(f);
    printf("cover: %s, %d x %d\n", out, SQ * UP, SQ * UP);
    return 0;
}
