/*
 * dev.c - developer tooling for the loop: see dev.h. The whole file is LK_DEV only; a shipping build compiles it to nothing.
 * Developer-only: it has no tally hook or trail kind on purpose (it measures the game, it is not played).
 */
#define KIT_SCREEN                          /* RGB and raw drawing are off limits here: see UI.md */
#include "kit.h"

#ifdef LK_DEV
#include <string.h>
#ifdef PP_DEV_ENV                              /* the pico-play guest has no environment (and no libc): hal_picoplay.c holds the window's LK_DEV_* values */
const char *pp_dev_env(const char *name);
#define DEV_GETENV pp_dev_env
#else
#include <stdlib.h>
#define DEV_GETENV getenv
#endif

int dev_days;

static bool panel;
static uint32_t now, last_bite, last_loss;     /* frames since the world began; when the last bite and the last crop eaten were (0: none) */
static uint16_t bites, losses;

static const char *env(const char *n) { const char *e = DEV_GETENV(n); return e && *e ? e : 0; }
static int num(const char **s)                 /* an optionally signed decimal number, the string moved past it (no libc atoi/sscanf: the freestanding build) */
{
    int neg = 0, v = 0;
    if (**s == '-') { neg = 1; (*s)++; }
    while (**s >= '0' && **s <= '9') v = v * 10 + (*(*s)++ - '0');
    return neg ? -v : v;
}
static int env_int(const char *n, int d) { const char *e = env(n); return e ? num(&e) : d; }

bool dev_autostart(void) { return env_int("LK_DEV_START", 0) != 0; }
uint32_t dev_seed(void) { return (uint32_t)env_int("LK_DEV_SEED", 0); }

void dev_crops(int bx, int hz, int gy, int n)
{
    for (int i = 0; i < n; i++) {
        int x = bx - 3 + i % 4, z = hz - 2 + i / 4 * 4;
        set_block(x, gy - 1, z, FARMLAND); set_block(x, gy, z, CROP2);
    }
}

static int moon_off(int want)                 /* days on from the calendar until the moon is at want (0 new, 512 full), within a month */
{
    int best = 0, bd = 1 << 20;
    for (int d = 0; d < 30; d++) {
        dev_days = d;
        int p = moon_phase(), e = p > want ? p - want : want - p;
        if (e > 512) e = 1024 - e;
        if (e < bd) { bd = e; best = d; }
    }
    return best;
}

static bool heal;

static bool dry_flat(int hx, int hz)          /* the house spot, the plot east of it and the walk to its far end: dry (above the sea) and nearly level */
{
    int lo = 1 << 20, hi = -1;
    for (int dx = -5; dx <= 16; dx += 3) for (int dz = -4; dz <= 4; dz += 4) {
        int h = height_at(hx + dx, hz + dz);
        if (h <= SEA + 1) return false;
        if (h < lo) lo = h;
        if (h > hi) hi = h;
    }
    return hi - lo <= 3;
}

static void snap_house(void)                  /* food: a house spot (build/loop's: 6, 16 in a cell) of the player's cell, or the nearest cell that has dry, level ground for it, so the plot lies in one cell */
{
    int cx = ffloor(P.x) >> 5, cz = ffloor(P.z) >> 5, bx = cx, bz = cz;
    for (int r = 0; r <= 6; r++) {
        bool found = false;
        for (int dz = -r; dz <= r && !found; dz++) for (int dx = -r; dx <= r && !found; dx++) {
            if ((dx < 0 ? -dx : dx) != r && (dz < 0 ? -dz : dz) != r) continue;
            if (dry_flat((cx + dx) * 32 + 6, (cz + dz) * 32 + 16)) { bx = cx + dx; bz = cz + dz; found = true; }
        }
        if (found) break;
    }
    P.x = (float)(bx * 32 + 6) + 0.5f; P.z = (float)(bz * 32 + 16) + 0.5f;
}

void dev_at(void)
{
    const char *at = env("LK_DEV_AT");
    int dx = 0, y = (int)P.y, dz = 0;
    if (at) {                                                  /* "dx,y,dz" */
        dx = num(&at); if (*at == ',') at++; else at = 0;
        if (at) { y = num(&at); if (*at == ',') at++; else at = 0; }
        if (at) { dz = num(&at); P.x += (float)dx; P.y = (float)y; P.z += (float)dz; }
    }
    if (env("LK_DEV_FOOD")) snap_house();
}

void dev_start(void)
{
    int night = env_int("LK_DEV_NIGHT", 0);
    const char *moon = env("LK_DEV_MOON");
    dev_days = moon ? moon_off(!strcmp(moon, "full") ? 512 : 0) : 0;
    if (night > 0) { M.day = (uint32_t)night; M.tod = (uint32_t)night_start(); }
    const char *food = env("LK_DEV_FOOD");
    if (food) {
        int px = ffloor(P.x), pz = ffloor(P.z), gy = colh_at(px, pz) < WH ? colh_at(px, pz) : (int)P.y;
        int bx = px + 8;                                           /* the plot east of you (build/loop's store): 4 across, 2 rows */
        P.y = (float)gy;
        for (int dz = -4; dz <= 4; dz++) for (int dx = -2; dx <= 18; dx++) {   /* the house, the plot and the walk to its far end: trees and the like cleared (the ground stays) */
            int x = px + dx, z = pz + dz, top = colh_at(x, z);
            for (int y = top; y < top + 8 && y < WH; y++) if (get(x, y, z) != AIR) set_block(x, y, z, AIR);
        }
        for (int dz = -3; dz <= 3; dz++) for (int dx = -5; dx <= 1; dx++) {   /* a small flat patch for the plot */
            set_block(bx + dx, gy - 1, pz + dz, GRASS);
            for (int y = gy; y < gy + 3 && y < WH; y++) set_block(bx + dx, y, pz + dz, AIR);
        }
        dev_crops(bx, pz, gy, !strcmp(food, "lean") ? 2 : 8);
        set_block(px + 1, gy, pz, TORCH);                      /* a basic player's torch at the house */
    }
    eco_clear();                                                   /* every cell its climate's, at this day */
    heal = env_int("LK_DEV_HEAL", 0) != 0;
    panel = env_int("LK_DEV_PANEL", 0) != 0;
    now = last_bite = last_loss = bites = losses = 0;
    dev_frame();
}

void dev_frame(void)
{
    now++;
    if (heal) { P.hp = 20; P.food = 20; }
}

/* ---------- the readout (F3, or LK_DEV_PANEL=1): real numbers from the game's own state, drawn through the kit ---------- */

void dev_toggle(void) { panel = !panel; }

void dev_hint(int kind, int arg)
{
    if (kind == TK_HARM && (arg & 7) == 2) { bites++; last_bite = now + 1; }
    if (kind == TK_NIGHT && arg == 126) { losses++; last_loss = now + 1; }     /* siege.c: a raider ate a crop */
}

#define DEV_LINES 6
#define DEV_W 232
#define DEV_H (DEV_LINES * KIT_LINE + 8)

static void ago(char *b, int n, uint32_t at)
{
    if (!at) { ui_fmt(b, n, "NONE"); return; }
    uint32_t h = (now + 1 - at) / (uint32_t)(LK_DAY_LEN / 24);
    ui_fmt(b, n, h ? "%uH AGO" : "NOW", (unsigned)h);
}

static void lines(char l[DEV_LINES][28])
{
    int x = ffloor(P.x), z = ffloor(P.z), p = moon_phase(), d = p > 512 ? p - 512 : 512 - p;
    const char *moon = !svc_today() ? "FULL" : d <= 64 ? "FULL" : d >= 448 ? "NEW" : p < 512 ? "WAXING" : "WANING";
    int near = 0;
    for (int i = 0; i < MAX_MOBS; i++)
        if (mobs[i].type == MOB_FOX && !mobs[i].pet) {
            float dx = mobs[i].x - P.x, dz = mobs[i].z - P.z;
            near += dx * dx + dz * dz < 32.0f * 32.0f;
        }
    int hunger = (int)(life_hunger(false, eco_count(x, z, EK_GRAZER), p) * 100.0f + 0.5f);
    char a[16], b[16];
    ui_fmt(l[0], 28, "%s %u  %s MOON", mood.night ? "NIGHT" : "DAY", (unsigned)M.day, moon);
    ui_fmt(l[1], 28, "FOOD %d  MICE %d", eco_food(x, z), eco_mice(x, z));
    ui_fmt(l[2], 28, "HUNGER %d%%  BOLD %d", hunger, eco_bold(x, z));
    ui_fmt(l[3], 28, "HUNTERS %d  NEAR %d", eco_count(x, z, EK_HUNTER), near);
    ago(a, sizeof a, last_bite); ago(b, sizeof b, last_loss);
    ui_fmt(l[4], 28, "BITES %u  LAST %s", (unsigned)bites, a);
    ui_fmt(l[5], 28, "LOST %u  LAST %s", (unsigned)losses, b);
}

rect_t dev_rect(void) { return (rect_t){VX + 2, VY + 2, DEV_W, DEV_H}; }

uint32_t dev_sig(void)
{
    if (!panel) return 0;
    char l[DEV_LINES][28];
    lines(l);
    uint32_t h = 2166136261u;
    for (int i = 0; i < DEV_LINES; i++) for (const char *c = l[i]; *c; c++) h = (h ^ (uint8_t)*c) * 16777619u;
    return h | 1;
}

void dev_hud(uint16_t *fb)
{
    if (!panel) return;
    char l[DEV_LINES][28];
    lines(l);
    rect_t r = dev_rect();
    kit_label(fb, r.x, r.y, r.w, r.h);
    for (int i = 0; i < DEV_LINES; i++) kit_text_clip(fb, r.x + 6, r.y + 3 + i * KIT_LINE, r.w - 12, l[i], i == 0 ? K_TITLE : i == 4 ? (bites ? K_BAD : K_MUTED) : i == 5 ? (losses ? K_BAD : K_MUTED) : K_TEXT);
}

size_t dev_ram(void) { return sizeof panel + sizeof now + sizeof last_bite + sizeof last_loss + sizeof bites + sizeof losses; }
#endif
