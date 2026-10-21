/*
 * hal_night.c - test host for the night sky (sky.c) and the rest of milestone 5
 * that is seen or heard: the moon's phase on known dates, the moon in the sky
 * at night at its bearing and not by day, stars only when it is dark and fixed
 * to the world, a falling star under the open sky, its crater with the gem
 * where the game said, the find, PLACES listing it; then travel by light,
 * the music's scale by season and the welcome's LAST TIME line (added with
 * those commits). Every frame is also checked like the selftest (dirty-rect
 * LCD == full render).
 *
 * usage: build/night [shot dir]   (exit status 1 on a failure; with a dir, PPM screenshots)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <sys/stat.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];
static int frames, mismatches, checks, fails;
static const char *dir;

uint32_t hal_time_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u);
}

void hal_present_rect(const uint16_t *fb, rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++)
        memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2);
}

void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static void shot(const char *name)
{
    if (!dir) return;
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = lcd[i];
        unsigned char rgb[3] = {(unsigned char)(((c >> 11) & 31) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63),
                                (unsigned char)((c & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void step(uint16_t held)
{
    input_t in = {0};
    in.held = held;
    runner_step(in);
    game_render_full(ref);
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) {
        int n = 0, fx = -1, fy = -1;
        for (int i = 0; i < SCREEN_W * SCREEN_H; i++) if (ref[i] != lcd[i]) { if (fx < 0) { fx = i % SCREEN_W; fy = i / SCREEN_W; } n++; }
        printf("mismatch frame %d scr %d: %d px, first at %d,%d (%04x vs %04x)\n", frames, scr, n, fx, fy, ref[fy * SCREEN_W + fx], lcd[fy * SCREEN_W + fx]);
        mismatches++; memcpy(lcd, ref, sizeof lcd);
    }
}
static void idle(int n) { while (n--) step(0); }
static void tap(uint16_t b) { step(b); step(0); }

static void stand(float x, float y, float z)
{
    P.x = x; P.y = y; P.z = z; P.vx = P.vz = P.vy = 0; P.hop = false; P.fall_top = y; P.flying = false;
    world_load(P.x, P.z);
}

static void aim_at(float x, float y, float z)
{
    float dx = x - P.x, dz = z - P.z, dy = y - (P.y + 1.6f + P.bob_y);
    P.yaw = atan2f(dz, dx);
    P.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
}

static void hover(int n) { for (int i = 0; i < n; i++) { P.flying = true; P.vy = 0; idle(1); } P.flying = false; }

/* pixels in the view's upper half that are not the sky colour (the moon, stars, a pillar...) */
static int sky_marks(int x0, int x1)
{
    int n = 0;
    for (int y = VY + TOAST_H + 8; y < VY + LK_VIEW_H / 2 - 8; y++)   /* under the toasts, over the crosshair */
        for (int x = x0; x < x1; x++) n += lcd[y * SCREEN_W + x] != render_sky_at(y);
    return n;
}

static bool starts(const char *s, const char *pre) { return !strncmp(s, pre, strlen(pre)); }
static bool toast_has(const char *pre)
{
    char a[40], b[40];
    for (int k = 0; k < 6; k++) if (toast_peek(k, a, b) && (starts(a, pre) || starts(b, pre))) return true;
    return false;
}

static int near_phase(int p, int want) { int d = p - want; if (d < 0) d = -d; if (d > 512) d = 1024 - d; return d; }

int main(int argc, char **argv)
{
    if (argc > 1) { dir = argv[1]; mkdir(dir, 0755); }
    runner_init();
    idle(3);

    /* ---------- the moon's phase on known dates ---------- */
    svc_day = 5;   CHECK(near_phase(moon_phase(), 0) <= 40, "2000-01-06: a new moon (%d)", moon_phase());
    svc_day = 20;  CHECK(near_phase(moon_phase(), 512) <= 40, "2000-01-21: a full moon (%d)", moon_phase());
    svc_day = 9056; CHECK(near_phase(moon_phase(), 512) <= 40, "2024-10-17: a full moon (%d)", moon_phase());
    svc_day = 9071; CHECK(near_phase(moon_phase(), 0) <= 40, "2024-11-01: a new moon (%d)", moon_phase());
    svc_day = 9000;

    /* ---------- a world at night, high in the open air: the moon and stars in the sky ---------- */
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    climate_hold(0, -1);                                   /* a clear sky: the sun, the moon, a quiet night (a front would grey them) */
    M.start = M.season = 1 + AUTUMN;                       /* an October world: the sky below was measured on its arcs */
    S.nights = NIGHTS_NONE;
    toast_clear();
    svc_day = 9056;                                        /* full moon */
    M.tod = LK_DAY_LEN / 4;
    stand(M.sx, 56, M.sz);
    P.pitch = 0.95f; P.yaw = PI_F / 2;                     /* up, looking +z: midnight's moon is there (56 degrees up) */
    hover(12);                                             /* (past the world's arrival out of the dark) */
    toast_clear(); idle(2);
    int day_marks = sky_marks(VX + 20, VX + LK_VIEW_W - 20);
    CHECK(sky_on && day_marks >= 20 && day_marks <= 400, "by day: the sun, and only the sun (%d marks)", day_marks);
    M.tod = (uint32_t)(night_start() + (LK_DAY_LEN - night_start() + LK_DAY_LEN / 25) / 2);   /* the middle of the night */
    hover(3);
    toast_clear(); idle(2);
    shot("01-midnight-full-moon");
    CHECK(sky_on, "at night the sky is drawn");
    int mid = sky_marks(VX + LK_VIEW_W / 2 - 40, VX + LK_VIEW_W / 2 + 40), all = sky_marks(VX, VX + LK_VIEW_W);
    CHECK(mid >= 30, "the full moon straight ahead at midnight, looking +z (%d marks in the middle)", mid);
    CHECK(all - mid >= 2, "and the brightest stars about (a full moon washes out the rest, build/moon) (%d marks elsewhere)", all - mid);
    P.yaw = -PI_F / 2;                                     /* the other way: no moon, stars only */
    hover(2); toast_clear(); idle(1);
    shot("01b-behind");
    int back_mid = sky_marks(VX + LK_VIEW_W / 2 - 40, VX + LK_VIEW_W / 2 + 40);
    CHECK(back_mid < mid / 3, "no moon behind (%d)", back_mid);
    /* stars are fixed to the world: the same picture twice, a different one after a turn */
    static uint16_t a1[SCREEN_W * 60], a2[SCREEN_W * 60];
    memcpy(a1, &lcd[(VY + TOAST_H + 8) * SCREEN_W], sizeof a1);
    idle(2);
    memcpy(a2, &lcd[(VY + TOAST_H + 8) * SCREEN_W], sizeof a2);
    CHECK(!memcmp(a1, a2, sizeof a1), "the stars hold still");
    P.yaw += 0.3f; hover(1); idle(1);
    memcpy(a2, &lcd[(VY + TOAST_H + 8) * SCREEN_W], sizeof a2);
    CHECK(memcmp(a1, a2, sizeof a1) != 0, "and turn with the world, not the screen");
    /* a new moon: hardly a disc */
    svc_day = 9071;
    P.yaw = PI_F / 2; hover(2); idle(1);
    int new_mid = sky_marks(VX + LK_VIEW_W / 2 - 40, VX + LK_VIEW_W / 2 + 40);
    CHECK(new_mid < mid / 2, "a new moon shows less (%d vs %d)", new_mid, mid);
    svc_day = 9063;                                        /* a week later: a half moon */
    hover(2); idle(1);
    int half_mid = sky_marks(VX + LK_VIEW_W / 2 - 40, VX + LK_VIEW_W / 2 + 40);
    CHECK(half_mid > new_mid && half_mid < mid, "a half moon in between (%d)", half_mid);
    shot("02-half-moon");
    svc_day = 9056;

    /* ---------- a falling star: a streak, then where it fell; the crater and the find ---------- */
    stand(M.sx, (float)colh_at(ffloor(M.sx), ffloor(M.sz)), M.sz);
    idle(5);
    M.star_on = 0;
    CHECK(sky_at(ffloor(P.x), ffloor(P.y + 1), ffloor(P.z)) == 0, "under the open sky");
    toast_clear();
    sky_fall_now(1234);
    CHECK(sky_falling() > 0, "a star is falling");
    P.pitch = 0.6f;
    idle(8);
    shot("03-falling-star");
    idle(40);
    CHECK(sky_falling() == 0, "the streak is over");
    int sx, sy, sz;
    bool landed = sky_star_where(&sx, &sy, &sz);
    CHECK(landed && toast_has("A STAR FELL!"), "it says a star fell (on %d)", landed);
    if (landed) {
        float dx = (float)sx - P.x, dz = (float)sz - P.z;
        CHECK(dx * dx + dz * dz >= 35 * 35 && dx * dx + dz * dz <= 95 * 95, "40-90 blocks away (%.0f)", sqrtf(dx * dx + dz * dz));
        CHECK(height_at(sx, sz) > SEA + 1, "on land");
        /* PLACES lists it */
        tap(BTN_START); tap(BTN_DOWN); tap(BTN_DOWN); tap(BTN_A);
        CHECK(scr == SC_PLACES, "PLACES (scr %d)", scr);
        shot("04-places-star");
        tap(BTN_DOWN); tap(BTN_A);                         /* MARK THIS SPOT, THE FALLEN STAR */
        int k, gx, gz;
        CHECK(scr == SC_PLAY && guide_on(&k, &gx, &gz) && k == SP_STAR && gx == sx && gz == sz, "the arrow points to it (kind %d)", k);
        /* go there: the crater is built, then found */
        stand((float)sx + 0.5f, 60, (float)sz + 12.5f);
        hover(5);
        CHECK(M.star_made, "the crater is built once the land is in the window");
        int found0 = album_count();
        int y0 = -1;
        for (int y = WH - 1; y > 0 && y0 < 0; y--) if (get(sx, y, sz) == GEM_ORE) y0 = y;
        CHECK(y0 > 0, "a gem ore in the middle (y %d)", y0);
        CHECK(y0 > 0 && get(sx + 1, colh_at(sx + 1, sz + 1) - 1, sz + 1) == CRYSTAL, "glowing crystal at a corner");
        stand((float)sx + 0.5f, (float)(y0 + 2), (float)sz + 7.5f);   /* a look at it from outside the find's reach */
        P.pitch = -0.3f; P.yaw = -PI_F / 2; hover(2); idle(1);
        CHECK(M.star_on, "seven blocks off: not found yet");
        shot("05-crater");
        stand((float)sx + 0.5f, (float)(y0 + 1), (float)sz + 2.5f);
        idle(3);
        CHECK(!M.star_on && M.stars_found == 1 && SES.star_found == 1, "found (on %d, found %u)", M.star_on, M.stars_found);
        int ks = 0;
        while (ks < nalbum && !(album[ks].kind == AL_PLACE && album[ks].id == PL_STAR)) ks++;
        CHECK(ks < nalbum && album_has(ks) && album_count() == found0 + 1, "a find for the collection (entry %d of %d, has %d; count %d -> %d)", ks, nalbum, ks < nalbum && album_has(ks), found0, album_count());
        CHECK(toast_has("THE FALLEN STAR!"), "and said so");
        idle(20);
        CHECK(!guide_on(&k, &gx, &gz), "the arrow went");
    }
    /* under a roof nothing falls: the frame's chance is skipped (the guard, not the odds) */
    M.star_on = 0;
    stand(M.sx, (float)colh_at(ffloor(M.sx), ffloor(M.sz)), M.sz);
    idle(2);
    int rx = ffloor(P.x), rz = ffloor(P.z), ry = ffloor(P.y) + 3;
    for (int dz = -2; dz <= 2; dz++) for (int dx = -2; dx <= 2; dx++) set_block(rx + dx, ry, rz + dz, PLANKS);
    idle(2);
    CHECK(sky_at(rx, ffloor(P.y + 1), rz) != 0, "a roof overhead");
    /* the day card and the welcome say a star waits */
    M.star_on = 1; M.star_made = 1; M.star_x = (int16_t)(rx + 70); M.star_z = (int16_t)rz;
    tap(BTN_START); tap(BTN_UP); tap(BTN_A);
    CHECK(scr == SC_BYE, "the goodbye card (scr %d)", scr);
    bool said = false;
    for (int i = 0; i < 7; i++) said |= starts(menu_info(i), "A FALLEN STAR WAITS");
    CHECK(!said, "no gold line for the star (KEEPER: the STAR lead is cut)");
    tap(BTN_A);


    /* ---------- travel by light: two lit lights, the list, the fade, the pets along; a beacon is a hub too ---------- */
    start_world(1, -1);                                    /* back into the world (the card above quit to the title) */
    idle(2);
    CHECK(in_world && scr == SC_PLAY, "in the world again (scr %d)", scr);
    toast_clear();
    {
        wonder_t ws[2];
        int nw = 0, cx0 = wonder_cell(ffloor(M.sx)), cz0 = wonder_cell(ffloor(M.sz));
        for (int r = 1; r <= 6 && nw < 2; r++)
            for (int cz = cz0 - r; cz <= cz0 + r && nw < 2; cz++)
                for (int cx = cx0 - r; cx <= cx0 + r && nw < 2; cx++) {
                    wonder_t w;
                    if (!wonder_in_cell(cx, cz, &w) || w.kind == WK_GEODE || w.kind == WK_RUIN) continue;
                    if (nw && ws[0].cx == cx && ws[0].cz == cz) continue;
                    ws[nw++] = w;
                }
        CHECK(nw == 2, "two wonders above ground near the start (%d)", nw);
        for (int k = 0; k < nw; k++) { world_load((float)ws[k].x, (float)ws[k].z); }
        /* light the first; using it alone: the hint */
        world_load((float)ws[0].x, (float)ws[0].z);
        CHECK(set_block(ws[0].x, ws[0].y, ws[0].z, LIT), "the first light lit (by the test)");
        bool stood = false;
        static const int8_t dd[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
        for (int dy = 0; dy >= -1 && !stood; dy--)
            for (int k = 0; k < 8 && !stood; k++) {
                int x = ws[0].x + dd[k][0], y = ws[0].y + dy, z = ws[0].z + dd[k][1], a = get(x, y, z), b = get(x, y + 1, z), u = get(x, y - 1, z);
                if (!(bflag[a] & F_SOLID) && !(bflag[b] & F_SOLID) && ((bflag[u] & F_SOLID) || u == WATER)) { stand((float)x + 0.5f, (float)y, (float)z + 0.5f); stood = true; }
            }
        CHECK(stood, "room to stand by it");
        M.tod = LK_DAY_LEN / 4;
        P.inv[P.sel] = (slot_t){0, 0, 0};
        idle(3);
        toast_clear();
        P.yaw = atan2f((float)ws[0].z + 0.5f - P.z, (float)ws[0].x + 0.5f - P.x);
        P.pitch = atan2f((float)ws[0].y + 0.5f - (P.y + 1.6f + P.bob_y), sqrtf(((float)ws[0].x + 0.5f - P.x) * ((float)ws[0].x + 0.5f - P.x) + ((float)ws[0].z + 0.5f - P.z) * ((float)ws[0].z + 0.5f - P.z)));
        idle(1);
        tap(BTN_L);
        CHECK(scr == SC_PLAY && toast_has("THIS WONDER IS LIT") && toast_has("LIGHT ANOTHER"), "one lit light: the hint, no list (scr %d)", scr);
        /* light the second (far away), a pet along, then use the first: the list, A travels */
        float ax = P.x, ay = P.y, az = P.z, ayaw = P.yaw, apitch = P.pitch;
        world_load((float)ws[1].x, (float)ws[1].z);
        CHECK(set_block(ws[1].x, ws[1].y, ws[1].z, LIT), "the second light lit");
        stand(ax, ay, az);
        P.yaw = ayaw; P.pitch = apitch;
        idle(2);
        int pet = pet_adopt(MOB_BUNNY, P.x + 1, P.y, P.z + 1);
        CHECK(pet >= 0, "a bunny comes along");
        idle(3);
        toast_clear();
        tap(BTN_L);
        CHECK(scr == SC_TRAVEL, "the list (scr %d)", scr);
        CHECK(travel_hubs() == 1, "one other hub (%d)", travel_hubs());
        CHECK(starts(menu_info(0), "JUMP BETWEEN THE WONDERS YOU LIT"), "what it is: %s", menu_info(0));
        shot("06-travel-list");
        tap(BTN_A);
        CHECK(scr == SC_PLAY && travel_fade() > 0, "the fade begins (scr %d, fade %d)", scr, travel_fade());
        idle(TRAVEL_FRAMES / 2 + 2);
        shot("07-travel-black");
        idle(TRAVEL_FRAMES);
        float dx = P.x - ((float)ws[1].x + 0.5f), dz = P.z - ((float)ws[1].z + 0.5f);
        CHECK(travel_fade() == 0 && dx * dx + dz * dz <= 3 * 3, "beside the other light (%.1f away)", sqrtf(dx * dx + dz * dz));
        CHECK(SES.travels == 1 && M.travels == 1 && toast_has("YOU FAST-TRAVELLED"), "counted and said");
        float pd = 99;
        for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type && mobs[i].pet == pet + 1) pd = sqrtf((mobs[i].x - P.x) * (mobs[i].x - P.x) + (mobs[i].z - P.z) * (mobs[i].z - P.z));
        CHECK(pd < 6, "the bunny came along (%.1f away)", pd);
        /* a beacon of the player's: a hub too, listed nearest first */
        int bx = ffloor(P.x) + 3, bz = ffloor(P.z) + 3, by = colh_at(bx, bz);
        CHECK(set_block(bx, by, bz, BEACON), "a beacon placed near");
        P.yaw = atan2f((float)ws[1].z + 0.5f - P.z, (float)ws[1].x + 0.5f - P.x);
        P.pitch = atan2f((float)ws[1].y + 0.5f - (P.y + 1.6f + P.bob_y), sqrtf(((float)ws[1].x + 0.5f - P.x) * ((float)ws[1].x + 0.5f - P.x) + ((float)ws[1].z + 0.5f - P.z) * ((float)ws[1].z + 0.5f - P.z)));
        idle(2);
        toast_clear();
        tap(BTN_L);
        char nm[24], wh[24];
        travel_hub_text(0, nm, wh, sizeof nm);
        CHECK(scr == SC_TRAVEL && travel_hubs() == 2 && !strcmp(nm, "YOUR BEACON"), "two hubs, the beacon first (scr %d, %d: %s)", scr, travel_hubs(), nm);
        tap(BTN_DOWN); tap(BTN_DOWN); tap(BTN_A);          /* STAY HERE */
        CHECK(scr == SC_PLAY && travel_fade() == 0, "STAY HERE: nothing happens (scr %d)", scr);
        /* the card says it */
        tap(BTN_START); tap(BTN_UP); tap(BTN_A);
        CHECK(scr == SC_BYE, "the goodbye card (scr %d)", scr);
        bool said_t = false;
        for (int i = 0; i < 7; i++) said_t |= starts(menu_info(i), "YOU FAST-TRAVELLED 1 TIME");
        CHECK(said_t, "the card: YOU FAST-TRAVELLED 1 TIME");
        tap(BTN_A);
    }

    /* ---------- music that fits: the scale of the season by day, minor at night; a welcome in sound ---------- */
    {
        const uint8_t *sp = music_scale(SPRING, false), *su = music_scale(SUMMER, false), *au = music_scale(AUTUMN, false),
                      *wi = music_scale(WINTER, false), *ni = music_scale(SUMMER, true);
        CHECK(sp[1] == 2 && sp[2] == 4 && sp[4] == 9, "spring: major pentatonic");
        CHECK(su[2] == 4 && su[4] == 10, "summer: mixolydian");
        CHECK(au[2] == 3 && au[4] == 9, "autumn: dorian");
        CHECK(wi[1] == 3 && wi[2] == 5, "winter: minor");
        CHECK(ni[1] == 3 && ni[4] == 10 && music_scale(SPRING, true) == ni, "night: minor, whatever the season");
        static int16_t snd[4096];
        for (int i = 0; i < 24; i++) game_audio(snd, 4096);  /* whatever was ringing, out (the echo can ring 3 s) */
        int quiet = 0;
        game_audio(snd, 4096);
        for (int i = 0; i < 4096; i++) quiet += snd[i] != 0;
        S.music = 1;
        music_welcome();
        int loud = 0;
        game_audio(snd, 4096);
        for (int i = 0; i < 4096; i++) loud += snd[i] != 0;
        CHECK(loud > 1000 && loud > quiet, "the welcome plays (%d samples, before %d)", loud, quiet);
        for (int i = 0; i < 20; i++) game_audio(snd, 4096);
    }

    /* ---------- the welcome: four lines at most, the pets' finds in one, LAST TIME from the diary ---------- */
    {
        start_world(1, -1);
        idle(2);
        toast_clear();
        pet_adopt(MOB_BOAR, P.x + 1, P.y, P.z + 1);
        pet_adopt(MOB_BUNNY, P.x - 1, P.y, P.z - 1);
        SES.lit++;                                         /* as lighting a light does: the diary notes it */
        idle(TARGET_FPS + 2);
        CHECK(save_world(1), "saved");
        quit_to_title();
        diary_t r;
        CHECK(diary_last(&r) && r.last == DV_LIT, "the visit's last thing: a light lit (%d)", r.last);
        svc_day += 2;
        start_world(1, -1);
        idle(1);
        char a[40], b[40];
        int nt = 0, finds = 0;
        for (int k = 0; k < 6; k++)
            if (toast_peek(k, a, b)) { nt += !starts(a, "COLLECTION"); finds += b[0] == '+'; }   /* (a find's toast: "+2 APPLE ...") */
        CHECK(nt <= 4, "the welcome's own lines: four at most (%d; a find's own toast does not count)", nt);
        CHECK(finds == 0, "no pets' finds while away (KEEPER: a daily reward, cut)");
        CHECK(toast_has("LAST TIME:") && toast_has("YOU LIT A WONDER"), "LAST TIME: YOU LIT A WONDER");
        CHECK(toast_has("WELCOME BACK!"), "the welcome first");
        for (int f = 0; f < 12 * TARGET_FPS; f++) idle(1);

        finds = 0;
        for (int k = 0; k < 6; k++) if (toast_peek(k, a, b)) finds += b[0] == '+';
        CHECK(finds == 0, "and none later (%d)", finds);
        svc_day -= 2;
        quit_to_title();
    }

    /* ---------- a present by day: a lantern comes down, a chest where it landed, found, opened ---------- */
    start_world(1, -1);
    idle(2);
    M.star_on = 0;
    M.tod = LK_DAY_LEN / 4;
    stand(M.sx + 10, M.sy + 30, M.sz);                     /* (off the start: a shaft there; the window first, then its ground) */
    hover(10);
    stand(M.sx + 10, (float)colh_at(ffloor(M.sx + 10), ffloor(M.sz)), M.sz);
    idle(5);
    CHECK(!mood.night, "by day");
    toast_clear();
    sky_gift_now(4321);
    CHECK(sky_falling() > 0, "a lantern is coming down");
    idle(60);
    float ld[3];
    if (sky_fall_dir(ld)) { P.yaw = atan2f(ld[2], ld[0]) + 0.15f; P.pitch = atan2f(ld[1], sqrtf(ld[0] * ld[0] + ld[2] * ld[2])) - 0.1f; }   /* (off the crosshair) */
    idle(1);
    int warm = 0;
    for (int y = VY; y < VY + LK_VIEW_H; y++) for (int x = VX; x < VX + LK_VIEW_W; x++) warm += lcd[y * SCREEN_W + x] == RGB565(255, 196, 96);
    CHECK(warm >= 4, "the lantern is seen in the sky (%d px)", warm);
    shot("09-lantern");
    idle(200);
    CHECK(sky_falling() == 0, "it is down (%d left)", sky_falling());
    {
        int gx, gy, gz, x2, y2, z2;
        bool down = sky_gift_where(&gx, &gy, &gz);
        CHECK(down && toast_has("A PRESENT CAME DOWN!"), "it says a present came down (on %d)", down);
        sky_gift_now(99);
        CHECK(!sky_falling(), "never two waiting");
        float dx = (float)gx - P.x, dz = (float)gz - P.z;
        CHECK(down && dx * dx + dz * dz >= 35 * 35 && dx * dx + dz * dz <= 95 * 95, "40-90 blocks away (%.0f)", sqrtf(dx * dx + dz * dz));
        CHECK(down && height_at(gx, gz) > SEA + 1, "on land");
        CHECK(save_world(1), "saved");
        S.lead_on = 0;
        start_world(1, -1);
        idle(2);
        CHECK(sky_gift_where(&x2, &y2, &z2) && x2 == gx && z2 == gz && toast_has("A PRESENT WAITS:"), "kept by the save, and the welcome says it waits");
        M.tod = LK_DAY_LEN / 4;
        tap(BTN_START); tap(BTN_DOWN); tap(BTN_DOWN); tap(BTN_A);
        CHECK(scr == SC_PLACES, "PLACES (scr %d)", scr);
        shot("10-places-present");
        tap(BTN_DOWN); tap(BTN_A);                         /* MARK THIS SPOT, A PRESENT */
        int k, ax, az;
        CHECK(scr == SC_PLAY && guide_on(&k, &ax, &az) && k == SP_GIFT && ax == gx && az == gz, "the arrow points to it (kind %d)", k);
        stand((float)gx + 0.5f, 60, (float)gz + 12.5f);
        hover(5);
        int cx = -1, cy = -1, cz = -1;
        CHECK(sky_gift_where(&cx, &cy, &cz) && get(cx, cy, cz) == CHEST, "a chest, once its land is in the window (%d)", get(cx, cy, cz));
        CHECK(bflag[get(cx, cy - 1, cz)] & F_SOLID && get(cx, cy - 1, cz) != LEAVES, "on the ground, not a treetop (%d)", get(cx, cy - 1, cz));
        stand((float)cx + 0.5f, (float)colh_at(cx, cz + 7) + 1, (float)cz + 7.5f);   /* above the ground there, looking at it */
        hover(2);
        aim_at((float)cx + 0.5f, (float)cy + 0.5f, (float)cz + 0.5f);
        idle(1);
        CHECK(sky_gift_where(&x2, &y2, &z2), "seven blocks off: not found yet");
        shot("11-present");
        int found0 = album_count(), have0 = 0, have1 = 0;
        for (int i = 0; i < INV_N; i++) have0 += P.inv[i].n;
        stand((float)cx + 0.5f, (float)cy, (float)cz + 1.5f);
        idle(3);
        CHECK(!sky_gift_where(&x2, &y2, &z2) && sky_gifts_found() == 1 && SES.gift_found == 1 && toast_has("A PRESENT!"), "found, and said so");
        aim_at((float)cx + 0.5f, (float)cy + 0.5f, (float)cz + 0.5f);
        idle(1);
        tap(BTN_L);
        for (int i = 0; i < INV_N; i++) have1 += P.inv[i].n;
        int kg = 0;
        while (kg < nalbum && !(album[kg].kind == AL_PLACE && album[kg].id == PL_GIFT)) kg++;
        CHECK(get(cx, cy, cz) == CHEST_OPEN && have1 > have0, "opened: what it held (%d -> %d things)", have0, have1);
        CHECK(kg < nalbum && album_has(kg) && album_count() > found0, "a find for the collection (count %d -> %d)", found0, album_count());
        idle(20);
        CHECK(!guide_on(&k, &ax, &az), "the arrow went");
    }

    printf("night: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches,
           fails || mismatches ? "FAIL" : "PASS");
    return fails || mismatches ? 1 : 0;
}
