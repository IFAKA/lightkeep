/*
 * hal_builder.c - the BUILD world (lightkeep.h MODE_BUILD): flat bare ground near and far, the builder's blocks in hand,
 * nights with no harm, a block placed is there after a save and a load, and the same seed in survival is not flat.
 *
 * usage: build/builder [start.ppm]   (exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

static int checks, fails;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int uneven(void)                    /* cells off the flat pattern, in columns near and far */
{
    static uint8_t c[WH];
    int bad = 0;
    for (int x = -600; x <= 600; x += 37)
        for (int z = -600; z <= 600; z += 41) {
            gen_column(x, z, c);
            for (int y = 1; y < WH; y++) bad += cell_id(c[y]) != (y < FLAT_Y - 3 ? STONE : y < FLAT_Y ? DIRT : y == FLAT_Y ? GRASS : AIR);
        }
    return bad;
}

int main(int argc, char **argv)
{
    game_init();
    start_world(1, MODE_BUILD);
    CHECK(M.mode == MODE_BUILD && CREATIVE(), "a build world with its powers");
    CHECK(uneven() == 0, "flat near and far (%d cells off)", uneven());
    CHECK((int)P.y == FLAT_Y + 1, "you stand on the grass (y %.2f)", (double)P.y);
    CHECK(P.inv[0].id == STONE && P.inv[5].id == GLASS && P.inv[8].id == PAINT0, "the builder's blocks in hand");

    int hurt = 0;
    M.day = 8;                                                     /* a late night: three hunters in survival */
    for (M.tod = LK_DAY_LEN * 3 / 4; M.tod >= LK_DAY_LEN * 3 / 4 && M.tod < LK_DAY_LEN - 60;) {
        input_t in = {0};
        runner_sim(in);
        hurt += P.hp < 20;
    }
    CHECK(hurt == 0, "a night without harm (%d frames hurt)", hurt);

    if (argc > 1) {                                                /* a picture of the start, by day, looking a little down */
        static uint16_t lcd[SCREEN_W * SCREEN_H];
        start_world(1, MODE_BUILD);
        P.pitch = -0.3f;
        for (int i = 0; i < 90; i++) { input_t in = {0}; runner_sim(in); }
        game_render_full(lcd);
        FILE *f = fopen(argv[1], "wb");
        if (f) {
            fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
            for (int j = 0; j < SCREEN_W * SCREEN_H; j++) {
                uint16_t q = lcd[j];
                unsigned char rgb[3] = {(unsigned char)((q >> 11) * 255 / 31), (unsigned char)((q >> 5 & 63) * 255 / 63), (unsigned char)((q & 31) * 255 / 31)};
                fwrite(rgb, 1, 3, f);
            }
            fclose(f);
        }
    }

    int x = (int)P.x + 3, z = (int)P.z;
    CHECK(set_block(x, FLAT_Y + 1, z, BRICKS), "a block placed");
    CHECK(save_world(1), "saved");
    start_world(-1, MODE_SURVIVAL);                                /* another world in between */
    CHECK(uneven() > 0, "survival land is not flat");
    start_world(1, -1);
    CHECK(M.mode == MODE_BUILD && uneven() == 0, "loaded: still a flat build world");
    CHECK(get(x, FLAT_Y + 1, z) == BRICKS, "loaded: the block is there (%d)", get(x, FLAT_Y + 1, z));

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
