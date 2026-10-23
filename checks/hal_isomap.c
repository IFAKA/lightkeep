/*
 * hal_isomap.c - map pictures of a saved world, to share: the camera's map
 * view (render.c, photo.c) drawn as big as you like into a PNG file.
 *
 * It reads the saves the Mac window writes (saves/slotN.sav and the photo
 * blobs) and never writes them. Built with a bigger RAM window (WIN) than the
 * console's, so the piece can be up to 160 blocks across, and one ray per
 * pixel. The picture is drawn as 320 x 240 tiles, each the same view moved
 * along the picture's plane (the map view has no perspective, so they join
 * exactly), and written as one PNG (zlib).
 *
 * usage: build/isomap [-s slot] [-n blocks] [-r turns] [-e degrees] [-p pixels]
 *                 [-t day|night|saved] [-photo k] [-d savedir] [out.png]
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <zlib.h>
#include "hal.h"
#include "../games/lightkeep/lightkeep.h"

#define MAX_N  160                         /* blocks across: the window is WIN, and depths stay under TCAP */
#define MARGIN 8                           /* pixels around the piece */

#if LK_SCALE != 1 || LK_VIEW_W != SCREEN_W || LK_VIEW_H != SCREEN_H || WIN < MAX_N + 16
#error "build isomap with the Makefile: one ray per pixel, the whole screen, a big window"
#endif

static const char *dir = "saves";

/* ---------- the host: nothing on screen or speaker; saves read, never written ---------- */

uint32_t hal_time_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u);
}

void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

uint32_t svc_today(void) { return (uint32_t)(time(NULL) / 86400) - 10957u; }
uint32_t svc_minutes(void) { return (uint32_t)(time(NULL) / 60) - 10957u * 1440u; }

static FILE *load_f, *blob_f[SVC_BLOBS];

bool svc_save_open(int slot) { (void)slot; return false; }
bool svc_save_write(const void *p, size_t n) { (void)p; (void)n; return false; }
bool svc_save_close(void) { return false; }
void svc_erase(int slot) { (void)slot; }

static long file_size(FILE *f)
{
    if (!f || fseek(f, 0, SEEK_END) != 0) return 0;
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    return n > 0 ? n : 0;
}

size_t svc_load_open(int slot)
{
    char p[512];
    if (load_f) fclose(load_f);
    snprintf(p, sizeof p, "%s/slot%d.sav", dir, slot);
    load_f = fopen(p, "rb");
    return (size_t)file_size(load_f);
}

bool svc_load_read(void *p, size_t n) { return load_f && fread(p, 1, n, load_f) == n; }

static FILE *blob_open(int b)
{
    if (b < 0 || b >= SVC_BLOBS) return NULL;
    if (!blob_f[b]) {
        char p[512];
        snprintf(p, sizeof p, "%s/blob%d.bin", dir, b);
        blob_f[b] = fopen(p, "rb");
    }
    return blob_f[b];
}

size_t svc_blob_size(int b) { return (size_t)file_size(blob_open(b)); }

bool svc_blob_read(int b, size_t off, void *p, size_t n)
{
    FILE *f = blob_open(b);
    return f && fseek(f, (long)off, SEEK_SET) == 0 && fread(p, 1, n, f) == n;
}

bool svc_blob_write(int b, size_t off, const void *p, size_t n) { (void)b; (void)off; (void)p; (void)n; return false; }
bool svc_blob_sync(int b) { (void)b; return false; }
void svc_blob_erase(int b) { (void)b; }

/* ---------- PNG ---------- */

static void chunk(FILE *f, const char *type, const uint8_t *d, uint32_t n)
{
    uint8_t len[4] = {(uint8_t)(n >> 24), (uint8_t)(n >> 16), (uint8_t)(n >> 8), (uint8_t)n};
    fwrite(len, 1, 4, f);
    fwrite(type, 1, 4, f);
    if (n) fwrite(d, 1, n, f);
    uLong c = crc32(crc32(0, (const Bytef *)type, 4), d, n);
    uint8_t cb[4] = {(uint8_t)(c >> 24), (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c};
    fwrite(cb, 1, 4, f);
}

static bool write_png(const char *path, const uint8_t *rgb, int w, int h)
{
    size_t raw_n = (size_t)h * (size_t)(w * 3 + 1);
    uint8_t *raw = malloc(raw_n);
    uLongf z_n = compressBound((uLong)raw_n);
    uint8_t *z = malloc(z_n);
    if (!raw || !z) { free(raw); free(z); return false; }
    for (int y = 0; y < h; y++) {                          /* filter 0 (none) on every row */
        raw[(size_t)y * (size_t)(w * 3 + 1)] = 0;
        memcpy(raw + (size_t)y * (size_t)(w * 3 + 1) + 1, rgb + (size_t)y * (size_t)w * 3, (size_t)w * 3);
    }
    bool ok = compress2(z, &z_n, raw, (uLong)raw_n, 9) == Z_OK;
    FILE *f = ok ? fopen(path, "wb") : NULL;
    if (f) {
        static const uint8_t sig[8] = {137, 'P', 'N', 'G', '\r', '\n', 26, '\n'};
        uint8_t ihdr[13] = {(uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w,
                            (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h, 8, 2, 0, 0, 0};
        fwrite(sig, 1, 8, f);
        chunk(f, "IHDR", ihdr, 13);
        chunk(f, "IDAT", z, (uint32_t)z_n);
        chunk(f, "IEND", NULL, 0);
        ok = fclose(f) == 0;
    } else ok = false;
    free(raw); free(z);
    return ok;
}

/* ---------- the picture ---------- */

static void usage(void)
{
    fprintf(stderr,
            "usage: build/isomap [options] [out.png]      (default out: map.png)\n"
            "  -s N        world slot 1..%d (default: the last one played)\n"
            "  -n N        blocks across, 8..%d (default 64; a photo: its own size)\n"
            "  -r N        quarter turns, 0..3 (default 0: from the corner behind the player)\n"
            "  -e DEG      tilt, 12..83 degrees (default 30: 2:1 pixel stairs)\n"
            "  -p N        pixels per block, 2..64 (default 12)\n"
            "  -t WHEN     day, night or saved (default day; a photo: its own time)\n"
            "  -photo K    a map photo of the world's album, K as the photo wall counts (1 = oldest)\n"
            "  -d DIR      the saves (default ./saves, as the Mac window writes them)\n",
            SVC_SLOTS - 1, MAX_N);
    exit(2);
}

int main(int argc, char **argv)
{
    int slot = 0, n = 0, turns = 0, ppb = 12, photo = 0;
    float el = 30;
    const char *when = NULL, *out = "map.png";
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "-h") || !strcmp(a, "--help")) usage();
        else if (a[0] != '-') out = a;
        else if (!v) usage();
        else {
            i++;
            if (!strcmp(a, "-s")) slot = atoi(v);
            else if (!strcmp(a, "-n")) n = atoi(v);
            else if (!strcmp(a, "-r")) turns = atoi(v);
            else if (!strcmp(a, "-e")) el = (float)atof(v);
            else if (!strcmp(a, "-p")) ppb = atoi(v);
            else if (!strcmp(a, "-t")) when = v;
            else if (!strcmp(a, "-photo")) photo = atoi(v);
            else if (!strcmp(a, "-d")) dir = v;
            else usage();
        }
    }
    if ((n && (n < 8 || n > MAX_N)) || turns < 0 || turns > 3 || el < 12 || el > 83 || ppb < 2 || ppb > 64 ||
        (when && strcmp(when, "day") && strcmp(when, "night") && strcmp(when, "saved")))
        usage();

    game_init();                                           /* textures, settings (the last world, the hat) */
    if (!slot) slot = S.last_slot ? S.last_slot : 1;
    if (slot < 1 || slot >= SVC_SLOTS) usage();
    cur_slot = slot;
    if (!load_world(slot)) { fprintf(stderr, "no world in slot %d (in %s/)\n", slot, dir); return 1; }
    in_world = true;
    held_light(0, 0, 0, 0);
    world_load(P.x, P.z);
    mobs_clear();
    update_sky();

    eye_t e;
    if (photo) {                                           /* as the wall shows it: its blocks, time, creatures */
        if (photo > photos_count()) { fprintf(stderr, "the album of slot %d has %d photos\n", slot, photos_count()); return 1; }
        photos_open_newest();
        photos_settle();
        input_t in;
        memset(&in, 0, sizeof in);
        photo_update(&in, photo - photos_count(), 0);         /* from the newest */
        view_eye(&e);
        if (!e.map) { fprintf(stderr, "photo %d is not a map (take it in the camera's MAP)\n", photo); return 1; }
        if (n) {
            float yaw = e.yaw, pel = -e.pitch;
            eye_t m = e;
            map_eye(&m, (float)(e.box[0] + e.box[3]) * 0.5f, (float)(e.box[2] + e.box[5]) * 0.5f, n / 2, yaw, pel);
            memcpy(e.box, m.box, sizeof e.box);
        }
    } else {
        float yaw = (float)ffloor(P.yaw / (PI_F / 2)) * (PI_F / 2) + PI_F / 4 - (float)turns * (PI_F / 2);
        memset(&e, 0, sizeof e);
        map_eye(&e, P.x, P.z, (n ? n : 64) / 2, yaw, el * (PI_F / 180));
        e.me = true; e.mx = P.x; e.my = P.y; e.mz = P.z; e.hat = S.hat; e.myaw = P.yaw;
        pets_place_near_player();
    }
    if (when && strcmp(when, "saved")) { M.tod = !strcmp(when, "day") ? LK_DAY_LEN / 4 : LK_DAY_LEN * 7 / 10; update_sky(); }
    else if (!when && !photo) { M.tod = LK_DAY_LEN / 4; update_sky(); }

    /* The piece's corners on the picture's plane (b right, a up, from its middle): the picture's size. */
    float cy = fcos(e.yaw), sy = fsin(e.yaw), se = fsin(-e.pitch), ce = fcos(-e.pitch);
    float rx = -sy, rz = cy, ux = cy * se, uy = ce, uz = sy * se;
    float mx = (float)(e.box[0] + e.box[3]) * 0.5f, my = (float)(e.box[1] + e.box[4]) * 0.5f, mz = (float)(e.box[2] + e.box[5]) * 0.5f;
    float b0 = 1e30f, b1 = -1e30f, a0 = 1e30f, a1 = -1e30f;
    for (int k = 0; k < 8; k++) {
        float x = (float)e.box[k & 1 ? 3 : 0] - mx, y = (float)e.box[k & 2 ? 4 : 1] - my, z = (float)e.box[k & 4 ? 5 : 2] - mz;
        float b = x * rx + z * rz, a = x * ux + y * uy + z * uz;
        if (b < b0) b0 = b;
        if (b > b1) b1 = b;
        if (a < a0) a0 = a;
        if (a > a1) a1 = a;
    }
    int w = (int)((b1 - b0) * (float)ppb) + 2 * MARGIN, h = (int)((a1 - a0) * (float)ppb) + 2 * MARGIN;
    uint8_t *rgb = malloc((size_t)w * (size_t)h * 3);
    if (!rgb) { fprintf(stderr, "out of memory\n"); return 1; }
    static uint16_t fb[SCREEN_W * SCREEN_H];
    e.th = (float)SCREEN_W * 0.5f / (float)ppb;           /* a tile's half width in blocks */
    eye_over = &e;
    for (int ty = 0; ty * SCREEN_H < h; ty++)
        for (int tx = 0; tx * SCREEN_W < w; tx++) {
            float b = b0 + ((float)(tx * SCREEN_W + SCREEN_W / 2 - MARGIN)) / (float)ppb;   /* the tile's middle */
            float a = a1 - ((float)(ty * SCREEN_H + SCREEN_H / 2 - MARGIN)) / (float)ppb;
            e.x = mx + rx * b + ux * a; e.y = my + uy * a; e.z = mz + rz * b + uz * a;
            cam_setup();
            render_rows(fb, 0, SCREEN_H);
            for (int y = 0; y < SCREEN_H && ty * SCREEN_H + y < h; y++)
                for (int x = 0; x < SCREEN_W && tx * SCREEN_W + x < w; x++) {
                    uint16_t c = fb[y * SCREEN_W + x];
                    uint8_t *p = rgb + ((size_t)(ty * SCREEN_H + y) * (size_t)w + (size_t)(tx * SCREEN_W + x)) * 3;
                    p[0] = (uint8_t)(((c >> 11) & 31) * 255 / 31);
                    p[1] = (uint8_t)(((c >> 5) & 63) * 255 / 63);
                    p[2] = (uint8_t)((c & 31) * 255 / 31);
                }
        }
    /* Cropped to what was drawn: the box's top is its highest block, which most of it does not reach. */
    uint8_t sky[3] = {(uint8_t)(((sky_col >> 11) & 31) * 255 / 31), (uint8_t)(((sky_col >> 5) & 63) * 255 / 63), (uint8_t)((sky_col & 31) * 255 / 31)};
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (memcmp(rgb + ((size_t)y * (size_t)w + (size_t)x) * 3, sky, 3)) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
    if (x1 >= 0) {
        x0 = x0 > MARGIN ? x0 - MARGIN : 0; y0 = y0 > MARGIN ? y0 - MARGIN : 0;
        x1 = x1 + MARGIN < w ? x1 + MARGIN : w - 1; y1 = y1 + MARGIN < h ? y1 + MARGIN : h - 1;
        int cw = x1 - x0 + 1;
        for (int y = y0; y <= y1; y++)
            memmove(rgb + (size_t)(y - y0) * (size_t)cw * 3, rgb + ((size_t)y * (size_t)w + (size_t)x0) * 3, (size_t)cw * 3);
        w = cw; h = y1 - y0 + 1;
    }
    if (!write_png(out, rgb, w, h)) { fprintf(stderr, "could not write %s\n", out); return 1; }
    printf("%s: %d x %d, %d x %d blocks, slot %d%s\n", out, w, h, e.box[3] - e.box[0], e.box[5] - e.box[2], slot,
           photo ? " (a photo)" : "");
    free(rgb);
    return 0;
}
