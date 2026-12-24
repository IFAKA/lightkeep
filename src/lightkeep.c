/*
 * lightkeep.c - a block-world survival game for the console (working title in
 * GAME_TITLE). Own code, own art, own names: no Mojang code or assets.
 *
 * The loop: punch trees -> craft planks, sticks, a crafting table -> wooden,
 * stone, iron tools (each tier mines the next ore) -> survive nights when
 * the land's hungry hunters come out -> farm, hunt boars ->
 * find Sky Gems deep down and craft with them. Creative mode builds freely; Today's Race gives everyone the
 * same world today and times the race to an iron pickaxe. Along the way:
 * pets (feed a boar or a bunny), painted blocks, glass and lamps to build with, world codes
 * to share, and a daily play-time limit parents can set.
 *
 * Files:
 *   world.c   endless terrain, the RAM ring of columns, edits, torch light, growth
 *   render.c  ray-marched view, light, small blocks, mob sprites (render_tex.c: the textures)
 *   items.c   items, mining speeds and drops, recipes, inventory, chest loot
 *   mobs.c    the wild ones from the cells round you, pets
 *   diary.c   the play diary: a record of each visit on flash, for build/report
 *   sky.c     the night sky of the real date: the moon's phase, stars, a star that falls and can be found
 *   ui.c      font, icons, HUD, toasts
 *   menus.c   title, slots, race, settings, parents, pause, endings
 *             (menus_entry.c letter entry, menus_inv.c inventory + crafting)
 *   audio.c   synthesizer: sound effects and sparse music
 *   save.c    world slots and settings through the host's storage service
 *   graves.c  a death's grave, holding what was carried
 *   lightkeep.c      this file: game flow, player, survival rules, goals, redraw logic
 *
 *
 * Controls (two sticks + 12 buttons, Minecraft gamepad layout):
 *   left stick move, right stick look, A jump (swim up / fly up), B sneak (fly
 *   down; does not walk off edges), R break / attack (hold), L use / place
 *   (hold to repeat), X / Y or D-pad left / right hotbar, SELECT inventory and
 *   crafting, START pause, double-tap A fly (creative).
 *
 * Redraw rule: the world view is redrawn only when something it shows changed
 * (camera, blocks, light, sky, mobs on screen, crack). The HUD band and the
 * toast band can be redrawn alone (the view rows under them are re-traced),
 * and a menu panel alone. Build-time knobs: see lightkeep.h.
 */
#include "lightkeep.h"
#include "kit.h"
#include <math.h>

/* The state of the ground struck or stepped on, as the G_* bits audio.c makes its sound from (Turchet 2016: a wet
   surface adds a liquid film, a frozen one rings, dry grass and leaves crackle): rain on the open ground or a wet land
   wets what holds water, a soaked one squelches; frost below freezing, squeaking snow ten degrees under; a dry land and
   autumn's leaves crackle; a snag's dead wood is light and short; lying snow covers the block under it. */
static int ground_at(int b, int x, int y, int z)
{
    bool win = in_window(x, z), open = sky_at(x, y + 1, z) == 0;
    int lk = win ? col_look(x, z) : 0, cw = win ? col_wet(x, z) : 0, t = climate_temp_now(x, z), g = 0;
    bool soaks = mat_of(b)->soak != 0, loose = bmat[b] == MAT_SOIL || bmat[b] == MAT_SAND || b == GRASS;
    if (soaks && ((open && climate_ground_wet() > 96) || cw >= 2)) g |= G_WET;
    if (loose && (cw >= 3 || (open && climate_ground_wet() > 200))) g |= G_WET | G_SOAK;
    if ((lk & 3) == LOOK_DRY || (b == LEAVES && season_shown() == AUTUMN)) g |= G_DRY;
    if (open && t < T_FREEZE) g |= G_FROZEN;
    if (open && t < T_FREEZE - 10 * DEG) g |= G_BITTER;
    if ((lk & LOOK_DEAD) && bmat[b] == MAT_WOOD) g |= G_DEAD;   /* (dead wood: not the ground under a mushroom) */
    if (open && snow_at(x, z)) g |= G_SNOWED;
    return g;
}

#define REACH  5.0f
#define PR     0.3f                        /* player half-width */
#define PH     1.75f                       /* player height */
#define EYE    1.6f
static float eye_h(void) { return raft.on == RAFT_RIDING ? 1.1f : EYE; }   /* you sit low in a boat */
#define TITLE_SEED 20251u

meta_t     M;
player_t   P;
settings_t S;
session_t  SES;
int        sky_S = 7, crack_stage, tgt_x, tgt_y = -1, tgt_z, aim_use;
uint16_t   sky_col;
int        cur_slot = -1;
bool       in_world;
bool       ui_kbm;
uint32_t   chosen_seed;
bool       code_typed;

static uint32_t frame, entropy;
static int  mine_x, mine_y = -1, mine_z, mine_prog, mine_need;
static bool mine_drop;
static int  use_t;

const char *const goal_name[NGOAL] = {
    "GET WOOD", "MAKE A CRAFTING TABLE", "WOODEN PICKAXE", "MINE STONE", "STONE PICKAXE",
    "LIGHT A TORCH", "SURVIVE THE FIRST NIGHT", "EAT SOMETHING", "BUILD A FURNACE", "MELT IRON",
    "IRON PICKAXE", "HARVEST WHEAT", "DEFEAT 5 HUNTERS", "OPEN A DUNGEON CHEST", "FIND A SKY GEM",
};

const char *game_name(void) { return "lightkeep"; }
bool game_wants_text(void) { return scr == SC_ENTRY; }   /* the letter entry: a keyboard types in it */

static int16_t slept_in[3];                                /* the bed you lie in */
size_t game_state_bytes(void)
{
    return world_ram() + render_ram() + mobs_ram() + ui_ram() + menus_ram() + sizeof M + sizeof P +
           sizeof S + sizeof SES + sizeof graves + guide_ram() + title_ram() + climate_ram() + storm_ram() + diary_ram() + tally_ram() + trail_ram() + sky_ram() + audio_ram() + eco_ram() + dev_ram() + small_ram() + signs_ram() + food_ram() + food_signs_ram() + stuck_ram() + fish_ram() + raft_ram() + dens_ram() + sizeof slept_in + 256;   /* misc */
}

/* ---------- goals ---------- */

void goal(int g)
{
    if ((M.goals >> g) & 1) return;
    M.goals |= 1u << g;
    SES.goals++;
    trail(TK_GOAL, g);
    if (M.mode == MODE_DAILY) {                            /* (the lists are muted: only the race announces a goal) */
        sfx(SFX_GOAL);                            /* the race: each goal's time against today's best run */
        unsigned t = M.frames / TARGET_FPS;
        char b[40];
        SES.split[g] = (uint16_t)(t + 1);
        if (S.best_day == M.daily_day && S.split[g]) {
            int d = (int)t - (int)(S.split[g] - 1);
            if (d < 0) ui_fmt(b, sizeof b, "%02u:%02u  %d S FASTER!", t / 60, t % 60, -d);
            else if (d > 0) ui_fmt(b, sizeof b, "%02u:%02u  %d S BEHIND YOUR BEST", t / 60, t % 60, d);
            else ui_fmt(b, sizeof b, "%02u:%02u  JUST AS YOUR BEST", t / 60, t % 60);
        } else ui_fmt(b, sizeof b, "%02u:%02u", t / 60, t % 60);
        toast(goal_name[g], b);
    }
    if (M.mode == MODE_DAILY && g == G_PICK3) {
        if (S.best_day != M.daily_day || M.frames < S.best_frames) {
            S.best_day = M.daily_day; S.best_frames = M.frames;
            memcpy(S.split, SES.split, sizeof S.split);    /* the best run's splits, to race next time */
        }
        settings_save();                                   /* (a menu opens: no play frame waits) */
        menu_open(SC_DAILY, 0);
    }
}

void craft_goals(int id)
{
    stuck_craft();
    if (id == TABLE) goal(G_TABLE);
    if (id == I_PICK1) goal(G_PICK1);
    if (id == I_PICK2) goal(G_PICK2);
    if (id == FURNACE) goal(G_FURNACE);
    if (id == I_IRON) goal(G_IRON);
    if (id == I_PICK3) goal(G_PICK3);
}

/* ---------- seasons: the real calendar's ---------- */

const char *const season_name[4] = {"SPRING", "SUMMER", "AUTUMN", "WINTER"};

/* The month (1..12) of a day counted from 2000-01-01 (Hinnant's civil-from-days). */
static int month_of(uint32_t d)
{
    int32_t z = (int32_t)d + 10957 + 719468, era = z / 146097;
    int32_t doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    return mp < 10 ? mp + 3 : mp - 9;
}

/* The player's own land, looked up from the host's time zone each time a world is made (and the half of the world with it).
   Green fields where the zone is unknown (a bare board) or not listed. */
static bool zone_in(const char *z, const char *list)
{
    for (const char *p = list; *p; p += strlen(p) + 1)
        if (!strncmp(z, p, strlen(p))) return true;
    return false;
}
/* How far from the equator the zone is: 1 the tropics (days hardly change), 2 the far north (long summer days), else 0. */
static int zone_lat(void)
{
    static int lat = -1;
    static const char tropic[] = "Asia/Singapore\0Asia/Bangkok\0Asia/Jakarta\0Asia/Manila\0Asia/Kuala_Lumpur\0Asia/Kolkata\0Asia/Ho_Chi_Minh\0"
        "Africa/Lagos\0Africa/Nairobi\0Africa/Accra\0Africa/Kinshasa\0America/Bogota\0America/Lima\0America/Panama\0America/Guayaquil\0"
        "America/Caracas\0America/Manaus\0";
    static const char far[] = "Europe/London\0Europe/Dublin\0Europe/Oslo\0Europe/Stockholm\0Europe/Helsinki\0Europe/Tallinn\0Europe/Riga\0"
        "Europe/Copenhagen\0Europe/Amsterdam\0Europe/Berlin\0Europe/Warsaw\0Europe/Moscow\0Atlantic/Reykjavik\0Asia/Novosibirsk\0"
        "Asia/Yakutsk\0America/Anchorage\0America/Whitehorse\0America/Yellowknife\0America/Edmonton\0";
    if (lat < 0) lat = zone_in(svc_zone(), tropic) ? 1 : zone_in(svc_zone(), far) ? 2 : 0;
    return lat;
}
static int zone_land(void)
{
    const char *z = svc_zone();
    static const char south[] = "Australia/\0Pacific/Auckland\0America/Argentina/\0America/Buenos_Aires\0America/Sao_Paulo\0America/Santiago\0"
        "America/Montevideo\0America/Asuncion\0America/Lima\0America/La_Paz\0Africa/Johannesburg\0Africa/Windhoek\0Africa/Maputo\0";
    static const char desert[] = "Africa/Cairo\0Africa/Tripoli\0Africa/Khartoum\0Africa/Windhoek\0Asia/Riyadh\0Asia/Dubai\0Asia/Qatar\0Asia/Kuwait\0"
        "Asia/Muscat\0Asia/Aden\0Asia/Baghdad\0Asia/Tehran\0Asia/Ashgabat\0Asia/Tashkent\0America/Phoenix\0America/Hermosillo\0";
    static const char cold[] = "Europe/Oslo\0Europe/Stockholm\0Europe/Helsinki\0Europe/Tallinn\0Europe/Riga\0Europe/Moscow\0Atlantic/Reykjavik\0"
        "Asia/Yekaterinburg\0Asia/Omsk\0Asia/Novosibirsk\0Asia/Krasnoyarsk\0Asia/Irkutsk\0Asia/Yakutsk\0Asia/Ulaanbaatar\0America/Anchorage\0"
        "America/Whitehorse\0America/Yellowknife\0America/Edmonton\0America/Winnipeg\0America/Toronto\0America/Montreal\0America/Halifax\0America/St_Johns\0";
    static const char forest[] = "Europe/Berlin\0Europe/Warsaw\0Europe/Prague\0Europe/Vienna\0Europe/Zurich\0America/New_York\0America/Vancouver\0America/Bogota\0"
        "America/Manaus\0America/Sao_Paulo\0Asia/Tokyo\0Asia/Seoul\0Asia/Singapore\0Asia/Jakarta\0Asia/Kuala_Lumpur\0Asia/Bangkok\0";
    if (*z && S.seasons != SEASONS_OFF) S.seasons = zone_in(z, south) ? SEASONS_SOUTH : SEASONS_NORTH;
    return zone_in(z, desert) ? Z_DESERT : zone_in(z, cold) ? Z_COLD : zone_in(z, forest) ? Z_WET : Z_PLAIN;
}

/* The real date is at most `before` days before the turn of the year or `after` days after it (a known place only). */
static bool near_new_year(int before, int after)
{
    uint32_t d = svc_today();
    if (!d || !*svc_zone()) return false;
    int c = (int)(d % 1461u), len = c < 366 ? 366 : 365, doy = c < 366 ? c : (c - 366) % 365;
    return doy >= len - before || doy <= after;
}

int season_of_date(void)                                   /* the real date's: where a new world's year begins */
{
    uint32_t d = svc_today() ? svc_today() : svc_born();
    if (!d || S.seasons == SEASONS_OFF) return SUMMER;    /* no clock, or the setting: always summer */
    int m = month_of(d), s = m >= 3 && m <= 5 ? SPRING : m >= 6 && m <= 8 ? SUMMER : m >= 9 && m <= 11 ? AUTUMN : WINTER;
    return S.seasons == SEASONS_SOUTH ? (s + 2) % 4 : s;
}

float world_year(void)
{
    int s0 = M.start ? M.start - 1 : M.season ? M.season - 1 : SUMMER;
    uint32_t d = (uint32_t)s0 * SEASON_D + (M.day ? M.day - 1u : 0u);
    return (float)(d % YEAR_D) + (float)M.tod / (float)LK_DAY_LEN;
}

int season_now(void) { return S.seasons == SEASONS_OFF ? SUMMER : (int)world_year() / SEASON_D; }

/* What the land wears where you stand, by its own warmth (climate.c season_at); out of a world, the calendar's. */
static int8_t shown = -1;
static int16_t shown_x, shown_z;                           /* where it was last read: a jump (travel, waking at home) reads it afresh */
int season_shown(void) { return shown >= 0 ? shown : season_now(); }
static void shown_tick(void)
{
    int x = ffloor(P.x), z = ffloor(P.z), jump = x - shown_x > 64 || shown_x - x > 64 || z - shown_z > 64 || shown_z - z > 64;
    shown_x = (int16_t)x; shown_z = (int16_t)z;
    int s = in_world ? season_at(x, z, jump ? -1 : shown) : -1;
    if (s >= 0 && s != shown) trail(TK_LEAF, s | season_now() << 2 | (shown < 0) << 4);
    shown = (int8_t)s;
}

/* A new season: said when its first day comes, after the land has shown it (snow, blossom, fallen apples). */
static void season_turn(void)
{
    int sn = season_now();
    if (M.season && M.season != sn + 1) {
        static const char *const what[4] = {"SAPLINGS GROW FAST, TREES BLOSSOM", "LONG DAYS, WHEAT GROWS FAST",
                                            "APPLES FALL FROM THE TREES", "LONG NIGHTS"};
        char b[32];
        ui_fmt(b, sizeof b, "IT IS %s NOW!", season_name[sn]);
        toast(b, what[sn]);
    }
    M.season = (uint8_t)(sn + 1);
}

#define DAY1_PCT 66                                        /* % of the day the first sunset is not before: 66% of 12 min less the 48 s start = minute 7.1 */
/* Sunset: summer days are long, winter nights are (the frame of the day it starts). */
int night_start(void)
{
    static const uint8_t pct[3][4] = {{58, 64, 54, 50}, {60, 61, 60, 59}, {58, 69, 53, 45}};   /* by zone_lat */
    int p = pct[zone_lat()][season_now()];
    if (M.day <= 1 && p < DAY1_PCT) p = DAY1_PCT;          /* the first day of a world is never short (PLAN 19.8: the first dusk at minute 7-8 in any season) */
    return LK_DAY_LEN * p / 100;
}

/* ---------- time of day ---------- */

mood_t mood;
static int screen_fade(void);
__attribute__((weak)) void hal_before_stall(void) {}   /* (a host with a sound queue defines it: pico/hal_pico.c) */
static int arrive_t;                       /* frames of a world's arrival left: it comes up out of the dark */
#define GO_F 6
#define GO_QUIT (-99)
static int go_t, go_slot, go_mode;
#define SPAWN_B 400                       /* height_at calls of the start's search in one frame */
static bool go_prep;                      /* (a new world's seed is fixed and its start is being searched, a piece a frame, in the dark) */        /* a world (or the title, go_slot GO_QUIT) asked for from a menu: the screen fades to black over GO_F frames, then it is made (the load stops the frame ~60 ms) */
static bool set_new;                       /* the settings' write (last world played) waits too */
static bool save_new;                      /* a new world's first save waits for the fade-in (a flash erase stops the chip ~45 ms) */
#define ARRIVE_F 10

void mood_tick(void)
{
    int sp = 0, cave = 0, tense = 0, t = director_tension();
    if (in_world && scr != SC_PLAY) return;                 /* paused: the view behind the menu stays as it was */
    if (in_world) {
        int s = sky_at(ffloor(P.x), ffloor(P.y + 1.0f), ffloor(P.z));
        sp = s == 0 ? 0 : P.y < SEA - 4 || s > SKY_R ? 2 : 1;   /* a cave: deep, or where no daylight reaches */
        cave = sp == 2 ? 16 : s > 1 ? (s - 1) * 16 / SKY_R : 0;   /* the cave's dark all round, with its echo; the farther the open sky (a shaft, a ravine, a roof's edge), the more of it */
        tense = t > 6000 ? (t - 6000) * 16 / 4000 : 0;        /* the music turns tense at 6,000: so does the picture */
    }
    mood.space = (uint8_t)sp;
    if (mood.cave != cave) mood.cave = (uint8_t)(mood.cave + (cave > mood.cave ? 1 : -1));   /* half a second in or out */
    if (mood.tense != tense && frame % 2 == 0) mood.tense = (uint8_t)(mood.tense + (tense > mood.tense ? 1 : -1));
}

void update_sky(void)
{
    int L = LK_DAY_LEN, t = (int)M.tod, rise = L / 25, set0 = night_start(), dl;
    if (t < rise) dl = t * 16 / rise;
    else if (t < set0) dl = 16;
    else if (t < set0 + rise) dl = 16 - (t - set0) * 16 / rise;
    else dl = 0;
    if (sky_eclipse() >= ECL_SUN) {                          /* the sun covered: light falls with the bare part, felt past 3/4 (a ring's past 7/8) */
        int ec = sky_eclipse_now(), bare = (256 - ec) * (sky_eclipse() == ECL_RING ? 8 : 4);
        if (bare < 256) dl = dl * bare / 256;
    }
    sky_S = 1 + (dl * 6 + 8) / 16;
    mood.night = sky_S <= 3;
    int r = 12 + (120 - 12) * dl / 16, g = 16 + (170 - 16) * dl / 16, b = 40 + (240 - 40) * dl / 16;
    int dusk = dl > 0 && dl < 16 ? 8 - (dl > 8 ? dl - 8 : 8 - dl) : 0;   /* 0..8: orange at sunset */
    if (dl > 0) { int am = stuck_amber(); if (am > dusk) dusk = am; }      /* (a player with no torch: amber a little early, stuck.c) */
    r += (235 - r) * dusk / 12; g += (130 - g) * dusk / 12; b += (80 - b) * dusk / 12;
    if (sky_S == 1) {                                       /* deep night: a full moon lights the land a step, a new one is darker */
        int ml = moon_light();
        if (ml > 0) { sky_S = 2; r = 22; g = 30; b = 66; }
        else if (ml < 0) { r = 7; g = 9; b = 26; }
    }
    int fl = storm_flash();                                 /* a bolt: the daylight lifts, the sky bleaches */
    if (fl) {
        sky_S += (fl * 5 + 127) / 255;
        if (sky_S > 7) sky_S = 7;
        r += (215 - r) * fl / 255; g += (222 - g) * fl / 255; b += (255 - b) * fl / 255;
    }
    sky_col = RGB565(r, g, b);
    sun_refresh();
}

/* ---------- physics ---------- */

static bool blocked(float x, float y, float z) { return box_blocked(x, y, z, PR, PH); }
void player_unbury(void) { for (int k = 0; k < 4 && blocked(P.x, P.y, P.z); k++) P.y = (float)(ffloor(P.y) + 1); }   /* the land grew where you stand (a dune, a tree): up onto it */

static bool in_water(float dy)            /* below the water's surface (flowing water is lower) */
{
    int x = ffloor(P.x), y = ffloor(P.y + dy), z = ffloor(P.z);
    return get(x, y, z) == WATER && (P.y + dy - (float)y) * 16 < (float)water_h16(x, y, z);
}

/* Which way the water around the player runs: the cells at the feet and the waist, averaged. */
static void current(float *cx, float *cz)
{
    int n = 0;
    *cx = *cz = 0;
    for (int k = 0; k < 2; k++) {
        int x = ffloor(P.x), y = ffloor(P.y + (k ? 0.9f : 0.1f)), z = ffloor(P.z);
        if (get(x, y, z) != WATER) continue;
        float fx, fz;
        water_flow(x, y, z, &fx, &fz);
        *cx += fx; *cz += fz; n++;
    }
    if (n > 1) { *cx *= 0.5f; *cz *= 0.5f; }
}

#define JUMP_V 0.30f                                       /* the A-button jump, and the auto-jump with it: ~1.25 blocks */

/* Move by (dx, dz). A wall that blocks the whole move may start an auto-jump; `touch` then closes
   the remaining gap to the wall (so the player ends flush with it, never short by a frame's move).
   Returns true only if the full move happened. */
static float step_dip;                                     /* the eye lags a step up and catches up (summed into P.bob_y) */

static bool walk(float dx, float dz, bool step_ok, bool careful, bool touch)
{
    bool edge = careful && P.on_ground;                     /* sneak: stay on the edge */
    bool wall = blocked(P.x + dx, P.y, P.z + dz);
    if (!wall && (!edge || blocked(P.x + dx, P.y - 0.6f, P.z + dz))) { P.x += dx; P.z += dz; return true; }
    if (wall && P.on_ground && !careful && !in_water(0.0f) &&   /* a ledge of half a block (a bed) is stepped up, no jump */
        !blocked(P.x + dx, P.y + 0.5f, P.z + dz) && !blocked(P.x, P.y + 0.5f, P.z)) {
        P.x += dx; P.z += dz; P.y += 0.5f;
        step_dip -= 0.5f;                                   /* the body is up at once, the eye climbs over a few frames */
        return true;
    }
    if (wall && step_ok && !careful) {
        if (!in_water(0.0f)) {
            if (!blocked(P.x + dx, P.y + 1.3f, P.z + dz) && !blocked(P.x, P.y + 1.3f, P.z))
                P.vy = JUMP_V;                              /* on land it is exactly the A-button jump, as in Minecraft */
        } else if (!in_water(0.6f)) {                       /* swimming, with the body up at the surface */
            if (!blocked(P.x + dx, P.y + 0.6f, P.z + dz) && !blocked(P.x, P.y + 0.6f, P.z)) {
                P.vy = 0.2f; P.hop = true;                  /* Minecraft's climb-out: 0.3 blocks/tick when the ledge is within 0.6 */
            } else if (!in_water(0.3f) && !blocked(P.x + dx, P.y + 1.3f, P.z + dz) && !blocked(P.x, P.y + 1.3f, P.z)) {
                P.vy = JUMP_V; P.hop = true;                /* a lip a block above the water: jump out like on land */
            }
        }
    }
    if (touch) {                                            /* bisect the free part of the move */
        float s = 0, h = 0.5f;
        for (int i = 0; i < 5; i++, h *= 0.5f) {
            float t = s + h;
            if (!blocked(P.x + dx * t, P.y, P.z + dz * t) &&
                (!edge || blocked(P.x + dx * t, P.y - 0.6f, P.z + dz * t))) s = t;
        }
        P.x += dx * s; P.z += dz * s;
    }
    return false;
}

/* Move on both axes at once (so a diagonal step-up climbs once), else slide along the wall.
   Returns the axes that moved: 1 = x, 2 = z. */
static int slide(float dx, float dz, bool step_ok, bool careful)
{
    if (dx != 0 && dz != 0 && walk(dx, dz, step_ok, careful, false)) return 3;
    int m = 0;
    if (dx != 0 && walk(dx, 0, step_ok, careful, true)) m |= 1;
    if (dz != 0 && walk(0, dz, step_ok, careful, true)) m |= 2;
    return m;
}

static void teleport(float x, float y, float z)
{
    float dx = x - P.x, dz = z - P.z;
    P.x = x; P.y = y; P.z = z;
    P.vx = P.vz = P.bob_y = 0; P.hop = false;
    if (dx * dx + dz * dz > (float)(WIN * WIN)) world_load(P.x, P.z);
    else world_stream(P.x, P.z);
    while (blocked(P.x, P.y, P.z) && P.y < BUILD_TOP) P.y += 1.0f;
    mobs_clear(); ping_clear();
    pets_place_near_player();
}


/* A worn coat cuts a bite by its tier (hide 25 percent, iron 45, gem 60; the hundredths carry over so a 3-hp bite is
   2, 2, 1 of its full 3 on average), and wears one bite. The hit still jolts you (knockback, sound, hearts): 0 hp is a
   bite the coat took whole. */
static int coat_cut(int dmg, float kx, float kz)
{
    static const uint8_t keep[4] = {100, 75, 55, 40};
    int t = items[P.coat.id].tier, c = P.coat_acc + dmg * keep[t];
    P.coat_acc = (uint8_t)(c % 100);
    if (--P.coat.dur == 0) {
        tally_broke(P.coat.id); trail(TK_BROKE, P.coat.id);
        toast("YOUR COAT FELL APART", items[P.coat.id].name);
        P.coat = (slot_t){0, 0, 0};
        sfx(SFX_TOOL_BREAK);
    }
    if (c / 100 == 0) { P.hurt_t = 10; slide(kx * 0.5f, kz * 0.5f, false, false); sfx(SFX_HURT); }
    return c / 100;
}

void player_hurt(int dmg, float kx, float kz, int cause)
{
    if (CREATIVE() || P.hp <= 0 || P.hurt_t) return;
    if (P.coat.n && cause == HC_BITE) dmg = coat_cut(dmg, kx, kz);
    if (dmg <= 0) return;
    if (cause == HC_BITE && raft_safe()) return;             /* a rider is not bitten: hunters pace the shore (mobs.c hunter_mind); this guards a raft drifted against land */
    hearts_hit(P.hp);
    tally_hurt(cause, dmg < P.hp ? dmg : P.hp, dmg >= P.hp);
    trail(dmg >= P.hp ? TK_DIED : TK_HURT, cause | trail_where());
    P.hp -= dmg;
    P.hurt_t = 10;
    slide(kx * 0.5f, kz * 0.5f, false, false);
    if (P.on_ground) P.vy = 0.2f;
    sfx(SFX_HURT);
    if (P.hp <= 0) { P.hp = 0; raft_leave(); sfx(SFX_DEATH); grave_make(); menu_open(SC_DEAD, 0); }
}

/* ---------- worlds ---------- */

static void reset_player(void)
{
    memset(&P, 0, sizeof P);
    raft_clear();
    P.hp = 20; P.food = 20; P.air = 300;
    storm_reset();
    P.pitch = -0.25f;
    P.on_ground = true;
}

static void show_world(void)
{
    world_arrive(P.x, P.z);
    apple_set(~1u - M.day);                                /* a new world or a load: the apples from its stock now */
    while (blocked(P.x, P.y, P.z) && P.y < BUILD_TOP) P.y += 1.0f;
    mobs_clear(); ping_clear(); stuck_reset();
    pets_place_near_player();
    update_sky();
    mine_y = tgt_y = -1; crack_stage = 0; aim_use = 0;
    sky_reset();
}

/* Back in a saved world: what grew while you were away (or who is glad to see you), a new season, what
   the player planned (else what waits), and what the last visit ended on. Four lines at most: the
   toast queue is an attention budget, and the fifth line would be the one dropped. */
static void welcome_back(int crops, int trees)
{
    char b[40], c[40] = "", w[40];
    int np = 0, first = -1, gx, gy, gz;
    for (int p = 0; p < MAX_PETS; p++) if (M.pets[p].type) { np++; if (first < 0) first = p; }
    ui_fmt(b, sizeof b, "WELCOME BACK! DAY %u", M.day);
    if (crops && trees) ui_fmt(c, sizeof c, trees > 1 ? "YOUR WHEAT AND TREES GREW!" : "YOUR WHEAT AND SAPLING GREW!");
    else if (crops) ui_fmt(c, sizeof c, "YOUR WHEAT IS RIPE!");
    else if (trees) ui_fmt(c, sizeof c, trees > 1 ? "YOUR SAPLINGS ARE TREES!" : "YOUR SAPLING IS A TREE!");
    else if (np) {
        char nm[9];
        pet_name(&M.pets[first], nm);
        ui_fmt(c, sizeof c, np > 1 ? "%s AND FRIENDS MISSED YOU!" : "%s IS HAPPY TO SEE YOU!", nm);
    }
    toast(b, c);
    season_turn();
    if (M.star_on) {
        sky_star_text(w, sizeof w);
        toast("A FALLEN STAR WAITS:", w);
    } else if (sky_gift_where(&gx, &gy, &gz)) {
        sky_gift_text(w, sizeof w);
        toast("A PRESENT WAITS:", w);
    }
    static const char *const last_words[NDV] = {"", "YOU WERE MINING", "YOU WERE BUILDING", "YOU DEFEATED A HUNTER", "",
                                                "YOU FOUND SOMETHING NEW", "YOU REACHED A GOAL", "YOU MADE A FRIEND", "",
                                                "", "", ""};   /* (the photo, request and wonder rows: an older visit's last, cut: no text) */
    diary_t r;
    if (diary_last(&r) && r.slot == cur_slot && r.mode == M.mode && r.last < NDV && last_words[r.last][0])
        toast("LAST TIME:", last_words[r.last]);           /* what the visit before ended on (its peaks, never its pits) */
}

#if defined(LK_AUTO_INIT) || defined(LK_AUTO_TICK)
/* (tests, scenes.sh) put the player somewhere by what is there: a spiral of 4-block steps round the spawn, columns made with gen_column.
   want 1: the nearest water at least 4 deep (mode 0: its shore, the nearest dry column on the way back; 1: swimming at its top; 2: 3 blocks down);
   want 2: the highest column within r (stand on it). Returns false if nothing was found. */
static bool auto_seek(int want, int mode, int rad)
{
    uint8_t col[WH];
    int sx = ffloor(P.x), sz = ffloor(P.z), bx = 0, bz = 0, by = -1, wx = 0, wz = 0;
    for (int r = 0; r <= rad && !(want == 1 && by >= 0); r++)
        for (int dz = -r; dz <= r; dz++)
            for (int dx = -r; dx <= r; dx++) {
                if ((dx < 0 ? -dx : dx) != r && (dz < 0 ? -dz : dz) != r) continue;
                int x = sx + dx * 4, z = sz + dz * 4, top = WH - 1;
                gen_column(x, z, col);
                while (top > 0 && cell_id(col[top]) == AIR) top--;
                if (want == 1) {
                    int d = 0;
                    if (cell_id(col[top]) == WATER) while (top - d > 0 && cell_id(col[top - d]) == WATER) d++;
                    if (d >= 4 && by < 0) { bx = wx = x; bz = wz = z; by = top; }
                } else if (top > by && cell_id(col[top]) != WATER) { bx = x; bz = z; by = top; }
            }
    if (by < 0) return false;
    if (want == 1 && mode == 0) {                           /* back toward the spawn, 2 blocks at a time, to dry ground */
        for (int k = 1; k <= 40; k++) {
            int x = bx + (sx - bx) * k / 40, z = bz + (sz - bz) * k / 40, top = WH - 1;
            gen_column(x, z, col);
            while (top > 0 && cell_id(col[top]) == AIR) top--;
            if (cell_id(col[top]) != WATER && top + 1 >= by) { bx = x; bz = z; by = top; break; }
            if (cell_id(col[top]) != WATER) { bx = x; bz = z; by = top; break; }
        }
    }
    if (want == 1) P.yaw = atan2f((float)(wz - bz), (float)(wx - bx));   /* facing the water */
    P.x = (float)bx + 0.5f; P.z = (float)bz + 0.5f;
    P.y = (float)(by + 1) - (want == 1 && mode == 1 ? 1.0f : want == 1 && mode == 2 ? 4.0f : 0.0f);
    return true;
}

/* n test mobs of a kind on the ground round the player, 4 to 14 blocks off, spread in front and round */
static void auto_mobs(int type, int n, int first)
{
    for (int i = 0; i < n && first + i < MAX_MOBS; i++) {
        float a = P.yaw + ((float)i - (float)n / 2) * 0.7f, d = 4.0f + (float)(i * 5 % 11);
        int x = ffloor(P.x + fcos(a) * d), z = ffloor(P.z + fsin(a) * d);
        if (!in_window(x, z)) continue;
        mob_t *m = &mobs[first + i];
        memset(m, 0, sizeof *m);
        m->type = (uint8_t)type; m->gene = (uint8_t)(100 + i * 9); m->hp = (int16_t)kind_hp(type, m->gene); m->home = (uint8_t)kind_home(x, z);
        m->x = (float)x + 0.5f; m->y = (float)colh[col_of(x, z)]; m->z = (float)z + 0.5f;
    }
}
/* torches on a 3-block grid, n x n, on the ground round the player */
static void auto_lit(int n, int blk)
{
    for (int i = -n / 2; i <= n / 2; i++)
        for (int j = -n / 2; j <= n / 2; j++) {
            int x = ffloor(P.x) + i * 3, z = ffloor(P.z) + j * 3;
            if (in_window(x, z)) set_block(x, colh[col_of(x, z)], z, blk);
        }
}
#endif


void start_world_fade(int slot, int mode) { if (!go_t) { go_slot = slot; go_mode = mode; go_t = GO_F; } }
void quit_to_title_fade(void) { start_world_fade(GO_QUIT, 0); }

/* Where the next new world starts: a typed code says it (the same start for everyone), the daily race is green fields, and
   any other world is in the player's own land. A world begun in the real winter outside a snowy land starts unfrozen. */
static void land_set(int mode)
{
    int own = zone_land();
    bool typed = code_typed && chosen_seed && mode != MODE_DAILY;
    spawn_land = typed ? (int)(chosen_seed & 3) : mode == MODE_DAILY ? Z_PLAIN : own;
    spawn_unfrozen = typed ? (chosen_seed & 4) != 0 : spawn_land != Z_COLD && season_of_date() == WINTER;
}

/* The seed a new world of this mode gets (the same answer twice once chosen_seed is set). */
static uint32_t start_seed(int mode)
{
    uint32_t today = svc_today();
#ifdef LK_DEV
    if (dev_seed() && mode != MODE_DAILY) chosen_seed = dev_seed();     /* developer: LK_DEV_SEED (dev.h) */
#endif
    uint32_t seed = mode == MODE_DAILY ? today * 2654435761u + 0x5EEDu
                    : chosen_seed ? chosen_seed : (entropy * 2246822519u) ^ (today * 3266489917u) ^ 0x9E3779B9u;
    seed &= 0x3FFFFFFFu;                                       /* 30 bits: a 6-letter world code */
    if ((mode == MODE_DAILY || !chosen_seed) && !spawn_plain_only) {   /* the code carries where its world starts */
        seed = (seed & ~7u) | (uint32_t)(spawn_land | (spawn_unfrozen ? 4 : 0));
        if (!seed) seed = 8;
    }
    return seed ? seed : 1;
}

void start_world(int slot, int mode)
{
    mobs_raid_set(0, NULL);                                      /* (a loaded world sets its own) */
    go_t = 0; go_prep = false;
    hal_before_stall();                                    /* the sound queue full: the load stops the frame ~60 ms */
    arrive_t = ARRIVE_F;
    save_new = set_new = false;
    cur_slot = mode == MODE_DAILY ? -1 : slot;
    if (cur_slot > 0 && S.last_slot != cur_slot) { S.last_slot = (uint8_t)cur_slot; set_new = true; }
    in_world = true;
    toast_clear();
    memset(&SES, 0, sizeof SES);
    SES.tamed = -1;
    diary_begin();
    if (mode < 0 && slot > 0 && load_world(slot)) {          /* continue a saved world */
            uint32_t today = svc_today(), away = today && M.last_today && today > M.last_today ? today - M.last_today : 0;
        int crops = 0, trees = 0, grass, moss, yrs = M.mode == MODE_BUILD ? 0 : world_away_years(away);   /* (nothing grows over a build) */
        if (yrs > 255 - M.aged) yrs = 255 - M.aged;
        M.aged = (uint8_t)(M.aged + yrs);                      /* nature ran on while you were away: the land is made in its new year */
        show_world();
        if (away) world_grow_away(away, &crops, &trees);
        int young = world_overgrow(yrs, &grass, &moss);
        player_unbury();                                       /* a tree grew where you stood */
        if (yrs) trail(TK_LIFE, LF_AWAY | yrs << 3);
        if (young) trail(TK_WILD, WA_FIELD | (young > 31 ? 31 : young) << 3);
        scr = SC_PLAY;
        welcome_back(crops, trees);
        music_welcome();
        return;
    }
    if (mode < 0) mode = MODE_SURVIVAL;
    land_set(mode);
    uint32_t today = svc_today(), seed = start_seed(mode);
    chosen_seed = 0;
    memset(&M, 0, sizeof M);
    memset(graves, 0, sizeof graves);
    guide_clear();
    sky_clear(); eco_clear(); small_clear(); signs_clear(); fish_clear(); dens_clear();
    M.seed = seed; M.mode = (uint8_t)mode; M.day = 1; M.tod = LK_START_TOD; M.start = (uint8_t)(season_of_date() + 1); M.season = M.start;
    if (*svc_zone() && svc_minutes()) {                    /* a known place and a clock: the first view is the player's hour */
        int h = (int)(svc_minutes() % 1440u / 60u);
        if (h >= 16 || h < 5) M.tod = LK_DAY_LEN * 45 / 100;       /* evening, or late at night: the golden hour before dusk */
        else if (h >= 11) M.tod = LK_DAY_LEN * 28 / 100;
    }
    M.daily_day = mode == MODE_DAILY ? today : 0;
    world_reset(seed);
#ifdef LK_COOP
    memset(coop_friends, 0, sizeof coop_friends);
#endif
    reset_player();
    world_spawn(&P.x, &P.y, &P.z);
    P.yaw = world_spawn_yaw();                             /* facing the tree the start was chosen for (PLAN 19.8) */
#ifdef LK_AUTO_AT                                          /* (tests) start somewhere else: {dx, y, dz} from the spawn */
    { static const int at[3] = LK_AUTO_AT; P.x += (float)at[0]; P.y = (float)at[1]; P.z += (float)at[2]; }
#endif
#ifdef LK_AUTO_GUIDE                                        /* (scenes.sh) the guide's marker on, that many blocks ahead and a sixth of it aside: the marker moves every frame while turning */
    guide_to(SP_SPOT, 0, ffloor(P.x) + LK_AUTO_GUIDE, ffloor(P.y) + 2, ffloor(P.z) + LK_AUTO_GUIDE / 6);
#endif
#ifdef LK_AUTO_INIT
    LK_AUTO_INIT;                                          /* (tests, scenes.sh) any statements after the spawn: set the clock, the weather, the player */
#endif
#ifdef LK_AUTO_CAVE                                        /* (tests) start in a cave room near the spawn: the first spot, in a spiral of 3-block steps, with 5 blocks of air between a floor and a roof, over a 7 x 7 plus */
    {
        uint8_t col[5][WH];
        static const int8_t o[5][2] = {{0, 0}, {3, 0}, {-3, 0}, {0, 3}, {0, -3}};
        bool found = false;
        for (int r = 0; r <= 12 && !found; r++)
            for (int dz = -r; dz <= r && !found; dz++)
                for (int dx = -r; dx <= r && !found; dx++) {
                    if ((dx < 0 ? -dx : dx) != r && (dz < 0 ? -dz : dz) != r) continue;
                    int x = ffloor(P.x) + dx * 3, z = ffloor(P.z) + dz * 3;
                    for (int k = 0; k < 5; k++) gen_column(x + o[k][0], z + o[k][1], col[k]);
                    for (int y = 6; y < WH - 12 && !found; y++) {
                        bool ok = true;
                        for (int k = 0; k < 5 && ok; k++) {
                            for (int h = 0; h < 5 && ok; h++) ok = cell_id(col[k][y + h]) == AIR;
                            ok = ok && cell_id(col[k][y - 1]) != AIR && cell_id(col[k][y + 5]) != AIR;
                        }
                        if (ok) { P.x = (float)x + 0.5f; P.y = (float)y + 1.0f; P.z = (float)z + 0.5f; found = true; }
                    }
                }
    }
#endif
#ifdef LK_DEV
    dev_at();
#endif
    M.sx = P.x; M.sy = P.y; M.sz = P.z;
    if (IS_CREATIVE(mode)) {
        static const uint8_t kit[9] = {GRASS, DIRT, STONE, COBBLE, PLANKS, LOG, STONEBRICK, TORCH, SAND};
        static const uint8_t build[9] = {STONE, PLANKS, LOG, STONEBRICK, BRICKS, GLASS, LAMP, TORCH, PAINT0};
        for (int i = 0; i < 9; i++) P.inv[i] = (slot_t){mode == MODE_BUILD ? build[i] : kit[i], 64, 0};
        P.flying = false;
    }
    show_world();
    if (!IS_CREATIVE(mode) && !spawn_plain_only) { float yw = P.yaw; world_spawn_plant(P.x, P.z, &yw); P.yaw = yw; world_spawn_coal(P.x, P.z, P.yaw); world_wild_wheat(P.x, P.z, P.yaw); if (near_new_year(12, 5)) world_lantern(P.x, P.z, P.yaw); }   /* a land with no tree by its start gets one, no coal in the open one ore (PLAN 19.8) */
#ifdef LK_DEV
    dev_start();
#endif
    scr = SC_PLAY;
    save_new = set_new = cur_slot > 0;                     /* (a new world's name too) */
    if (IS_CREATIVE(mode)) toast(mode == MODE_BUILD ? "BUILD MODE" : "CREATIVE MODE", HINT("A TWICE: FLY", "SPACE TWICE: FLY"));
    else if (mode == MODE_DAILY) toast("TODAY'S RACE: GO!", "GET AN IRON PICKAXE");
    /* survival: no word on day 1; the world is the first thing said (PLAN.md, learned by playing) */
}

#ifdef LK_COOP
/* The friend's copy of the host's world: the same seed in a world with no slot (never saved), where the host stands. */
void coop_start(const meta_t *m, float x, float y, float z)
{
    chosen_seed = m->seed;
    start_world(-1, MODE_SURVIVAL);
    uint32_t seed = M.seed;
    M = *m;
    M.seed = seed; M.mode = MODE_SURVIVAL;
    P.x = x; P.y = y; P.z = z; P.vy = 0;
    show_world();
}
#endif

static void load_title_world(void)
{
    in_world = false;
    toast_clear();
    memset(&M, 0, sizeof M);
    memset(graves, 0, sizeof graves);
    guide_clear();
    sky_clear(); eco_clear(); small_clear(); signs_clear(); fish_clear(); dens_clear();
    cur_slot = S.last_slot;                                /* behind the title: the world played last */
    bool saved = cur_slot > 0 && load_world(cur_slot);
    if (!saved) {                                          /* none (or it was deleted): the stock one */
        memset(&M, 0, sizeof M);
        memset(graves, 0, sizeof graves);
        guide_clear();
    sky_clear(); eco_clear(); small_clear(); signs_clear(); fish_clear(); dens_clear();
            M.tod = LK_DAY_LEN / 4; M.day = 1;
        world_reset(TITLE_SEED);
        reset_player();
        spawn_land = Z_PLAIN;
        world_spawn(&P.x, &P.y, &P.z);
    }
    memset(P.inv, 0, sizeof P.inv);
    show_world();
    title_begin(saved);
    cur_slot = -1;
}

void title_back(void) { load_title_world(); }

bool save_bad;                                             /* the last save of the world was refused (slot full, flash fault) */

/* The power can go at any moment (PLAN 19 step 6): the world saves itself. What a save holds is remembered (the table's change count and a
   hash of the bag); a second later, if either moved, the clock starts; the save comes at the first quiet moment (no button or stick for
   AUTO_QUIET_S) after AUTO_AFTER_S, and at AUTO_MAX_S whatever you are doing, so at most AUTO_MAX_S of what you changed is ever lost. */
#define AUTO_AFTER_S 10                                    /* seconds after a change before a quiet moment may save */
#define AUTO_MAX_S   30                                    /* seconds after a change by which the save is made, busy or not */
#define AUTO_QUIET_S 1                                     /* seconds with no input that make a moment quiet */
#define AUTO_HUNT_S  90                                    /* while a hunter watches or chases you the busy save waits (a 125-300 ms stall mid-fight), up to this */
#define AUTO_HUNTED  4000                                  /* director_tension at the watch stage */
#define START_OFF_F  (2 * TARGET_FPS)                      /* frames of START held that mean "switch off": save and show the wallpaper */
static uint32_t auto_edits, auto_bag, auto_wait;           /* held by the last save; seconds since the first change it lacks (0: none) */
static uint32_t busy_f;                                    /* the last frame with a button or a stick moved */
static uint16_t start_hold;                                /* frames START has been held */
static uint32_t bag_hash(void)
{
    uint32_t h = 2166136261u;
    const uint8_t *p = (const uint8_t *)P.inv;
    for (size_t i = 0; i < sizeof P.inv; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}
static bool auto_more;                                     /* a save has started and more regions wait: the next seconds go on at once (no change waits for a quiet moment twice) */
static void auto_mark(void) { auto_more = false; auto_edits = edits_changes; auto_bag = bag_hash(); auto_wait = 0; }
void autosave_loaded(void) { auto_mark(); }
uint32_t save_count;

bool save_now(bool say)                                    /* every save of the world: a refusal is counted, shown, and never taken for a save */
{
    MNOTE(MN_SAVE, 1);
    if (cur_slot <= 0) return true;
    if (save_world(cur_slot)) { save_bad = false; auto_mark(); save_count++; return true; }
    trail(TK_SAVE, say);
    if (say || !save_bad) toast("COULD NOT SAVE", "FREE SPACE AND TRY AGAIN");   /* told: a refused save has no body in the world (once, not each try) */
    save_bad = true;
    return false;
}

static bool save_auto(void)                                /* an autosave: one region of the changes a tick, the slot with the last (a power cut loses at most what the next tick saves) */
{
    MNOTE(MN_SAVE, 1);
    int r = save_world_step(cur_slot);
    auto_more = r == 2;
    if (r == 1) { save_bad = false; auto_mark(); save_count++; return true; }
    if (r == 2) return true;                               /* (not marked: the next second goes on) */
    trail(TK_SAVE, 0);
    if (!save_bad) toast("COULD NOT SAVE", "FREE SPACE AND TRY AGAIN");   /* told: a refused save has no body in the world (once, not each try) */
    save_bad = true;
    return false;
}

void quit_to_title(void)
{
    hal_before_stall();                                    /* (the same: the save and the title's load) */
    arrive_t = ARRIVE_F;                                   /* the title comes up out of the dark too */
    go_t = 0;
    diary_end(DE_TITLE);                                   /* (already over if the goodbye card said so) */
    save_now(false);
    settings_save();
    load_title_world();
    menu_open(SC_SEEYA, 0);
}

void respawn(void)
{
    P.hp = 20; P.food = 20; P.air = 300; P.vy = 0; P.fall_top = 0; P.vx = P.vz = P.bob_y = 0; P.hop = false;
    int x, y, z;
    bool bed = guide_home(&x, &y, &z);                     /* on the home bed, if it is still there */
    if (bed) {
        teleport((float)x + 0.5f, (float)y + 0.5f, (float)z + 0.5f);   /* on the bed, half a block up */
        if (!is_bed(get(x, y, z))) { guide_home_lost(); bed = false; toast("YOUR BED WAS GONE", "YOU WOKE UP AT THE START"); }
    }
    if (!bed) teleport(M.sx, M.sy, M.sz);
    scr = SC_PLAY;
    guide_respawned();
    if (grave_new(&x, &y, &z)) guide_to(SP_GRAVE, 0, x, y, z);   /* the arrow points to it */
    char a[40], b[40];
    if (grave_where(a, b, sizeof a)) toast(a, b[0] ? b : "YOUR THINGS WAIT IN YOUR GRAVE");
}

/* ---------- actions ---------- */

static slot_t *held_slot(void) { return &P.inv[P.sel]; }
static int held_id(void) { return held_slot()->n ? held_slot()->id : 0; }

static void wear(void)
{
    slot_t *s = held_slot();
    if (CREATIVE() || !s->n || !tool_max(s->id) || items[s->id].kind == K_COAT) return;   /* (a coat wears under bites) */
    if (--s->dur == 0) {
        tally_broke(s->id); trail(TK_BROKE, s->id);
        toast("YOUR TOOL BROKE", items[s->id].name);
        s->n = 0; s->id = 0;
        sfx(SFX_TOOL_BREAK);
    } else if (s->dur == tool_max(s->id) / 10) toast("YOUR TOOL IS WEARING OUT", items[s->id].name);   /* answer (a use just wore it; once, as dur only falls) */
}
void tool_wear(int n) { while (n-- > 0 && held_slot()->n) wear(); }

/* A pickup is a quiet tick under the break sound that made it, the same pitch every time (no rising ladder). */
static uint32_t pick_at;
static int pick_run;

bool bag_first(int id);                                    /* items.c: crafting stock goes to the bag */

static void give(int id, int n)
{
    if (!id || !n) return;
    if (inv_add(id, n)) { toast("INVENTORY FULL", "PRESS E TO TRASH SOMETHING"); return; }   /* answer */
    if (bag_first(id)) ui_pickup(id, n);
    pick_run = frame - pick_at < 40;
    pick_at = frame;
    sfx_soft(SFX_PICKUP, pick_run ? 0.18f : 0.35f);       /* always there, never over the break: quiet, the first of a run a little clearer */
}

/* Bees (WORLD.md rule 26): flowers by a field bring the insects that pollinate and eat its pests, a tenth more wheat
   (wildflower strips by winter wheat, Tschumi 2016); seen first as bees, gold motes over the flowers by a warm day. */
static bool near_kind(int x, int y, int z, int lo, int hi)    /* a block lo..hi within 4 blocks */
{
    for (int dx = -4; dx <= 4; dx++) for (int dz = -4; dz <= 4; dz++) for (int dy = -1; dy <= 1; dy++) {
        int b = get(x + dx, y + dy, z + dz);
        if (b >= lo && b <= hi) return true;
    }
    return false;
}
static void bees_tick(void)
{
    if (frame % 3 || sky_S < 6) return;                          /* by day: 4 columns near you looked at */
    for (int j = 0; j < 4; j++) {
        uint32_t h = hash4((int)frame, j, 0, 93);
        int x = ffloor(P.x) + (int)(h % 21) - 10, z = ffloor(P.z) + (int)(h >> 5 & 31) % 21 - 10, y = colh_at(x, z);
        for (int k = y - 1; k <= y && k < WH; k++) {
            int b = get(x, k, z);
            if (b < FLOWER_R || b > FLOWER_W || !near_kind(x, k, z, CROP0, CROP2)) continue;   /* only a field's flowers: the sign of what they do */
            if (climate_temp_now(x, z) >= T_FREEZE + 6 * DEG && climate_weather_at(x, z) <= 96) fx_glint(x, k, z, 1);   /* bumblebees fly from about 6 C, not in the rain */
        }
    }
}

/* Food signs (DESIGN.md, Food): hungry, with nothing to eat in the bag, food in view gets a warm glint (an apple on
 * its leaf, a mushroom, a grazer), oftener the hungrier; gone once there is food in the bag or the stomach is fuller.
 * Only shown, never told (a hungry player's eye goes to food a little anyway: Piech 2010, weakly). */
static uint32_t sign_from;                   /* M.frames + 1 when the signs came on, 0 off */
static bool meat_told;                       /* raw meat eaten and its answer said, this session */
size_t food_signs_ram(void) { return sizeof sign_from + sizeof meat_told + sizeof auto_edits * 5 + sizeof start_hold; }   /* (+ the autosave's counters) */

bool food_signs(void)
{
    return !CREATIVE() && M.mode != MODE_DAILY && P.hp > 0 && P.food <= 13 && food_stock() - P.food < 4;   /* (an apple's worth carried: not empty-handed) */
}

static void food_glint(int x, int y, int z) { fx_glint(x, y, z, 2); }

bool food_sign_at(int x, int y, int z)
{
    if (!sign_from) return false;
    food_glint(x, y, z);
    return true;
}

void food_got(int fs)
{
    if (!sign_from) return;
    uint32_t min = (M.frames + 1 - sign_from) / (60 * TARGET_FPS);
    trail(TK_FOOD, fs | (min > 31 ? 31 : min) << 3);
}

int food_at(int x, int y, int z, int *gx, int *gy, int *gz)   /* food a hungry eye would see in this cell (FS_*, 0 none); g: the open cell its glint shows in */
{
    int b = get(x, y, z);
    *gx = x; *gy = y; *gz = z;
    if (b == LEAVES) {
        if (!leaf_apple(x, y, z)) return 0;
        int sx = P.x < (float)x ? -1 : 1, sz = P.z < (float)z ? -1 : 1;   /* an apple is seen from the open side: under it, else the side toward you */
        if (get(x, y - 1, z) == AIR) { *gy = y - 1; return FS_APPLE; }
        if (get(x + sx, y, z) == AIR) { *gx = x + sx; return FS_APPLE; }
        if (get(x, y, z + sz) == AIR) { *gz = z + sz; return FS_APPLE; }
        if (get(x - sx, y, z) == AIR) { *gx = x - sx; return FS_APPLE; }
        if (get(x, y, z - sz) == AIR) { *gz = z - sz; return FS_APPLE; }
        return 0;
    }
    return b > FLOWER_R && b <= FLOWER_W && plant_form(b, x, y, z) == PF_MUSH ? FS_MUSH : 0;
}

bool food_seen(int x, int y, int z)                     /* the open cell (x, y, z) in the eye's sight: nothing solid between */
{
    float ex = P.x, ey = P.y + eye_h(), ez = P.z, dx = (float)x + 0.5f - ex, dy = (float)y + 0.5f - ey, dz = (float)z + 0.5f - ez;
    float m = fabsf(dx) > fabsf(dy) ? fabsf(dx) : fabsf(dy);
    int n = (int)((m > fabsf(dz) ? m : fabsf(dz)) * 3.0f);
    for (int i = 1; i < n; i++) {                         /* a third of a block a step on the longest axis, short of the cell itself */
        float t = (float)i / (float)n;
        if (bflag[get(ffloor(ex + dx * t), ffloor(ey + dy * t), ffloor(ez + dz * t))] & F_SOLID) return false;
    }
    return true;
}

/* Where a sign goes this tick, if anywhere (FS_*: what it is on): a grazer near and in front, else the first food in
 * six columns of the view's cone, 3 to 16 blocks out, seen from the eye (no block between). Pure: a check asks it the same as the tick. */
int food_sign_pick(uint32_t f, int *gx, int *gy, int *gz)
{
    for (int i = 0; i < MAX_MOBS; i++) {
        mob_t *m = &mobs[i];
        float dx = m->x - P.x, dz = m->z - P.z;
        if (m->type != MOB_BOAR || m->pet || m->dying || dx * dx + dz * dz > 20 * 20 || dx * fcos(P.yaw) + dz * fsin(P.yaw) < 0) continue;
        if (hash4((int)f, i, 1, 96) % 3 == 0) { *gx = ffloor(m->x); *gy = ffloor(m->y) + 1; *gz = ffloor(m->z); return FS_MEAT; }
    }
    for (int j = 0; j < 6; j++) {
        uint32_t h = hash4((int)f, j, 0, 96);
        float a = P.yaw + (float)((int)(h & 255) - 128) * (0.6f / 128), d = 3.0f + (float)(h >> 8 & 15) * 0.85f;
        int x = ffloor(P.x + fcos(a) * d), z = ffloor(P.z + fsin(a) * d), top = colh_at(x, z), k;
        if (top >= WH) continue;
        for (int y = top - 1; y > top - 15 && y > 0; y--)
            if ((k = food_at(x, y, z, gx, gy, gz)) && food_seen(*gx, *gy, *gz)) return k;
    }
    return 0;
}

static void food_signs_tick(void)
{
    bool on = food_signs();
    if (on != (sign_from != 0)) {
        if (on) { sign_from = M.frames + 1; trail(TK_FOOD, (uint32_t)P.food << 3); }
        else { food_got(FS_GONE); sign_from = 0; }
    }
    int x, y, z;
    if (on && frame % (uint32_t)food_sign_period() == 0 && food_sign_pick(frame, &x, &y, &z)) food_glint(x, y, z);
}

int food_sign_period(void) { return 6 + P.food * 18 / 13; }   /* frames between looks, the hungrier the oftener: 0.8 s at 13, 0.2 s near 0 */

static void give_drop(int b, int x, int y, int z)
{
    int n, id = block_drop(b, hash4(x, y, z, (uint32_t)M.mined), &n);
    if (b == LEAVES) id = leaf_apple(x, y, z) ? I_APPLE : id == SAPLING ? SAPLING : AIR;   /* the apple is the leaf's own (items.c leaf_apple): the drawn one, the given one */
    if (id == I_APPLE) food_got(FS_APPLE);
    int pf = plant_form(b, x, y, z);
    if (b >= FLOWER_R && b <= FLOWER_W) trail(TK_PLANT, pf | season_now() << 3 | (pf == PF_MUSH ? 0 : ps_h(plant_shape(pf, x, y, z)) - 1) << 5);   /* a wild plant picked: its form (world.h), its height from its place (climate.c plant_shape) */
    if (b >= FLOWER_R && b <= FLOWER_W && pf != PF_MUSH) trail(TK_HUE, ps_t(plant_shape(pf, x, y, z)) | (form_flowers(pf) ? b - FLOWER_R : 4) << 3);   /* its colours from its place */
    if ((b == GRASS || b == DIRT) && worm_dig(b, x, y, z)) give(I_WORM, 1);   /* a spade of soil: now and then a worm */
    if (pf == PF_MUSH) { if (b != FLOWER_R) { give(I_MUSHROOM, 1); food_got(FS_MUSH); } return; }   /* the red one with white spots (fly agaric) is no food */
    if (pf == PF_GRASS) { if (hash4(x, y, z, 95 + (uint32_t)M.mined) % 3 == 0) give(I_SEEDS, 1); return; }   /* tall grass: now and then its seed */
    if (pf == PF_REED || pf == PF_FERN) return;            /* (a flowerless one: no flower to keep) */
    if (b != CROP2) { give(id, n); return; }
    give(id, n);
    give(I_SEEDS, 1 + (int)(hash4(x, y, z, 77 + (uint32_t)M.mined) % 2));
    bool fl = near_kind(x, y, z, FLOWER_R, FLOWER_W), bee = fl && hash4(x, y, z, 94 + (uint32_t)M.mined) % 8 == 0;
    if (bee) give(id, 1);                                      /* the bees' share: 1 in 8 harvests */
    trail(TK_CROP, 2 | fl << 5 | bee << 6);
}

/* A chest opened: what it gave, said at once, two things a line; the best news first. */
static void loot_chest(int x, int y, int z)
{
    loot_t lo[LOOT_N];
    int n;
    bool jackpot;
    n = chest_loot(x, y, z, lo, &jackpot);
    sfx(SFX_CHEST);
    if (jackpot) sfx(SFX_ALBUM);
    char line[3][40];
    int nl = 0;
    line[0][0] = 0;
    for (int i = 0; i < n && nl < 3; i++) {                 /* "+3 IRON BAR  +4 COAL" */
        char one[24];
        ui_fmt(one, sizeof one, "+%d %s", lo[i].n, items[lo[i].id].name);
        int len = (int)strlen(line[nl]);
        if (len && len + 2 + (int)strlen(one) > 30) { if (++nl == 3) break; line[nl][0] = 0; len = 0; }
        ui_fmt(line[nl] + len, 40 - len, "%s%s", len ? "  " : "", one);
    }
    if (nl < 3 && line[nl][0]) nl++;
    toast_now(jackpot ? "A RARE FIND: 3 SKY GEMS!" : "THE CHEST HELD:", n ? line[0] : "NOTHING YOUR BAG HAD ROOM FOR");
    for (int i = jackpot ? 0 : 1; i < nl; i++) toast(i == 0 && jackpot ? "THE CHEST HELD:" : "AND:", line[i]);
    goal(G_CHEST);
}

void drop_unheld(int x, int y, int z)                      /* a torch, plant or door with nothing under it */
{
    int b = get(x, y, z);
    if (!(bflag[b] & F_SUB) && !is_bed(b)) return;
    if (b == DOOR) {
        int lo = door_low(x, y, z);
        bool whole = get(x, lo + 1, z) == DOOR;
        if (whole && (bflag[get(x, lo - 1, z)] & F_SOLID)) return;
        door_remove(x, lo, z);                             /* both halves: one door, and none for a lone half */
        if (whole && !CREATIVE()) give_drop(DOOR, x, lo, z);
        return;
    }
    if (b == TORCH ? torch_wall(x, y, z) >= 0 : (bflag[get(x, y - 1, z)] & F_SOLID) != 0) return;
    set_block(x, y, z, AIR);
    if (is_bed(b)) guide_bed_gone(x, y, z);
    if (!CREATIVE()) give_drop(b, x, y, z);
}

static void break_block(int x, int y, int z, int b, bool drops)
{
    if ((b == LOG || b == LOG_X || b == LOG_Z) && !edits_have(x, y, z)) {   /* measured: wood from which age, form and shape of tree */
        tree_t t = {0}; int st = tree_at(x, z, &t), f = t.flags;
        if (st >= 0) trail(TK_LIFE, LF_WOOD | st << 3 | tree_form(x, z) << 6);
        if (st >= TS_GROWN && st <= TS_SNAG) trail(TK_TREE, t.habit | !!(f & TR_GIANT) << 2 | !!(f & TR_FLAG) << 3 | !!(f & TR_LEAN) << 4 | !!(f & TR_STAG) << 5 | !!(f & TR_SPIRE) << 6);
    }
    if (b == DOOR) door_remove(x, y, z);                   /* both halves; it drops once, below */
    else if (!set_block(x, y, z, AIR)) { toast("WORLD MEMORY FULL", "CANNOT CHANGE MORE BLOCKS"); return; }
    if (is_bed(b)) guide_bed_gone(x, y, z);                 /* its base goes from the places */
    sfx_ground(ground_at(b, x, y, z)); sfx_block(b, 1, hash4(x, y, z, 5));
    if (drops && (b == COAL_ORE || b == IRON_ORE || b == GEM_ORE) && !CREATIVE()) { sfx(b == GEM_ORE ? SFX_ORE_GEM : SFX_ORE); if (SES.ores < 255) SES.ores++; }
    if (b == CROP2 && !CREATIVE() && SES.harvest < 255) SES.harvest++;
    fx_break(x, y, z, b);
    M.mined++;
    SES.mined++;
    tally_mined(b); trail(TK_MINE, b);
    drop_unheld(x, y + 1, z);                              /* torches and crops fall with their support */
    drop_unheld(x + 1, y, z); drop_unheld(x - 1, y, z);    /* wall torches too */
    drop_unheld(x, y, z + 1); drop_unheld(x, y, z - 1);
    if (CREATIVE()) return;
    if (drops) give_drop(b, x, y, z);
    if (b == CHEST) { loot_chest(x, y, z); }   /* broken unopened: the loot still comes out */
    wear();
    if (b == LOG || b == LOG_X || b == LOG_Z) goal(G_LOG);
    if ((b == STONE || b == COBBLE) && drops) goal(G_STONE);
    if (b == GEM_ORE && drops) goal(G_GEM);
    if (b == CROP2) goal(G_FARM);
}

static void eat(void)
{
    slot_t *s = held_slot();
    if (P.food >= 20 && M.mode != MODE_DAILY && P.hp >= 20) { toast("YOU ARE NOT HUNGRY", "FEED A BOAR OR BUNNY?"); return; }
    if (s->id == I_RAW_MEAT && !meat_told) { meat_told = true; toast("RAW MEAT FILLS YOU A LITTLE", "COOKED IN A FURNACE: MORE"); }   /* answer */
    P.food += items[s->id].food;
    if (P.food > 20) P.food = 20;
    tally_spent(s->id, 1); trail(TK_EAT, s->id);
    P.eat_id = s->id;
    if (--s->n == 0) s->id = 0;
    sfx(SFX_EAT);
    P.eat_t = 10;                                          /* the hand brings it up */
    goal(G_FOOD);
}

static bool bucket_used;                     /* one bucket action per press, not per repeat */
static bool door_press;                      /* this press opened or closed a door (or opened a grave): its repeats do nothing more */
static bool grave_hit;                       /* break is held since it opened a grave: no more until it is let go */

static bool water_is_source(int x, int y, int z)
{
    const edit_t *e = edit_find(x, y, z);
    return get(x, y, z) == WATER && !(e && e->b > WFLOW);
}

/* One bucket of the held stack becomes `id`. */
static void swap_held(int id)
{
    slot_t *s = held_slot();
    if (--s->n == 0) { s->id = (uint8_t)id; s->n = 1; }
    else inv_add(id, 1);
}

/* An empty bucket takes the water source in the crosshair (flowing water cannot be taken). */
static void scoop(void)
{
    hit_t w;
    if (bucket_used) return;
    pick_wet(REACH, &w);
    if (w.b != WATER) return;
    bucket_used = true;
    for (int hop = 0; hop < 12 && !water_is_source(w.x, w.y, w.z); hop++) {   /* flowing water: the bucket follows it upstream to where it starts */
        static const int8_t up[5][3] = {{0, 1, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
        int cl = water_level(w.x, w.y, w.z), bl = cl, bk = -1;
        for (int k = 0; k < 5; k++) {
            int nx = w.x + up[k][0], ny = w.y + up[k][1], nz = w.z + up[k][2];
            if (get(nx, ny, nz) != WATER) continue;
            int l = k == 0 ? (cl == 8 || water_level(nx, ny, nz) == 0 ? 0 : 99) : water_level(nx, ny, nz);
            if (k && l == 8) continue;
            if (k == 0 && l == 99) continue;
            if (l < bl || (k == 0 && cl == 8)) { bl = l; bk = k; }
        }
        if (bk < 0) break;
        w.x += up[bk][0]; w.y += up[bk][1]; w.z += up[bk][2];
    }
    if (!water_is_source(w.x, w.y, w.z)) { toast("ONLY STILL WATER FILLS A BUCKET", "TRY THE SPOT WHERE IT STARTS"); return; }   /* answer */
    if (!set_block(w.x, w.y, w.z, AIR)) { toast("WORLD MEMORY FULL", "CANNOT CHANGE MORE BLOCKS"); return; }
    sfx(SFX_SCOOP);
    if (!CREATIVE()) swap_held(I_WATER_BUCKET);
}

/* ---------- doors ---------- */

/* Would the door at x, y (lower half), z in state s be in the player or a mob (who would be stuck in it)?
   Returns 1 the player, 2 a mob, 0 neither. A pet in it is moved out of it first (a chase is no time
   for a pet to hold the door). */
static int door_in_way(int x, int y, int z, int s)
{
    float b[4];
    door_box(s, b);
    float x0 = (float)x + b[0], x1 = (float)x + b[1], z0 = (float)z + b[2], z1 = (float)z + b[3];
    if (P.x - PR < x1 && P.x + PR > x0 && P.z - PR < z1 && P.z + PR > z0 && P.y < (float)(y + 2) && P.y + PH > (float)y) return 1;
    if (!mobs_in_box(x0, (float)y, z0, x1, (float)(y + 2), z1)) return 0;
    return mobs_clear_door(x0, (float)y, z0, x1, (float)(y + 2), z1, P.x, P.z) ? 0 : 2;   /* a pet steps out of the way */
}

static void door_use(int x, int y, int z)
{
    door_press = true;                                      /* held: it does not flap, nor place through the doorway */
    y = door_low(x, y, z);
    int s = door_state(x, y, z) ^ DOOR_OPEN, in = door_in_way(x, y, z, s);
    if (in) { toast_now("SOMETHING IS IN THE WAY", in == 1 ? "STEP OUT OF THE DOORWAY" : "A CREATURE IS IN THE DOORWAY"); return; }
    door_set_state(x, y, z, s);
    int hs = door_side((s & 7) | DOOR_OPEN) ^ 1;            /* the far end from the hinge: a double door's other leaf is there */
    int nx = x + (hs == 0) - (hs == 1), nz = z + (hs == 2) - (hs == 3);
    if (get(nx, y, nz) == DOOR && get(nx, y - 1, nz) != DOOR) {
        int ns = door_state(nx, y, nz);
        if ((ns & 3) == (s & 3) && (ns >> 2 & 1) != (s >> 2 & 1) && (ns & DOOR_OPEN) != (s & DOOR_OPEN) && !door_in_way(nx, y, nz, (ns & 7) | (s & DOOR_OPEN)))
            door_set_state(nx, y, nz, (ns & 7) | (s & DOOR_OPEN));
    }
    sfx(s & DOOR_OPEN ? SFX_DOOR : SFX_DOOR_SHUT);
}

/* A door goes in two open cells on a solid block, closed on the side toward the player, hinged on the
   player's left, or on the right when it would pair with a door on the left (double doors open apart). */
static bool place_door(int x, int y, int z)
{
    if (y + 1 >= BUILD_TOP || get(x, y, z) != AIR || get(x, y + 1, z) != AIR || !(bflag[get(x, y - 1, z)] & F_SOLID)) return false;
    float fx = fcos(P.yaw), fz = fsin(P.yaw);
    bool along_x = (fx < 0 ? -fx : fx) >= (fz < 0 ? -fz : fz);
    int side = along_x ? (fx > 0 ? 1 : 0) : (fz > 0 ? 3 : 2), hinge = along_x ? fx > 0 : fz < 0;
    int hs = door_side(side | hinge << 2 | DOOR_OPEN);      /* the hinge's side: the neighbour there */
    int nx = x + (hs == 0) - (hs == 1), nz = z + (hs == 2) - (hs == 3);
    if (get(nx, y, nz) == DOOR && get(nx, y - 1, nz) != DOOR && (door_state(nx, y, nz) & 7) == (side | hinge << 2)) hinge ^= 1;
    int s = side | hinge << 2;
    if (door_in_way(x, y, z, s)) return false;
    if (!set_door(x, y, z, s)) { toast("WORLD MEMORY FULL", "CANNOT CHANGE MORE BLOCKS"); return false; }
    return true;
}

/* ---------- beds ---------- */

/* A bed: its base is home (you wake up here after dying); at night, with no hungry hunter
   on you (the HUD's danger box, director_danger), sleep skips to the morning. */
#define SLEEP_FRAMES 60                                    /* 2 s: 1 s to black, 1 s back */
static int sleep_t;                                        /* frames of sleep left, 0 = awake */
int sleep_fade(void) { int k = sleep_t - SLEEP_FRAMES / 2; return !sleep_t ? SLEEP_FRAMES / 2 : k < 0 ? -k : k; }   /* view_fade's k; full light awake */
bool sleeping_at(int *x, int *y, int *z) { *x = slept_in[0]; *y = slept_in[1]; *z = slept_in[2]; return sleep_t > SLEEP_FRAMES / 2; }   /* up again when the morning comes, at the black */
static char sleep_sub[32];                                 /* the toast's second line, for the morning (when no dawn card comes) */

static void bed_use(int x, int y, int z)
{
    if (sleep_t) return;
    int hx, hy, hz;
    bool was = guide_home(&hx, &hy, &hz) && hx == x && hy == y && hz == z;
    int n = guide_bed(x, y, z);
    char a[32], b[32];
    if (!n) { sfx(SFX_NO); toast_now("TOO MANY BASES", "REMOVE ONE IN PAUSE > PLACES"); return; }   /* answer */
    ui_fmt(a, sizeof a, "HOME SET: BASE %d", n);
    sfx(SFX_OK);
    if (M.tod < (uint32_t)night_start()) {                 /* day: only the home */
        if (was) toast_now("THIS BED IS YOUR HOME", "YOU WILL WAKE UP HERE");
        else toast_now(a, "YOU WILL WAKE UP HERE");
        return;
    }
    int on;
    if (director_danger(&on) > 0) {
        toast_now("YOU CAN'T SLEEP NOW", "HUNTERS ARE WATCHING");
        if (!was) toast(a, "YOU WILL WAKE UP HERE");
        return;
    }
    tally_ev(TE_SLEEP); trail(TK_SLEEP, 0);
    slept_in[0] = (int16_t)x; slept_in[1] = (int16_t)y; slept_in[2] = (int16_t)z;
    sleep_t = SLEEP_FRAMES;                                /* the screen fades; the morning comes at the black */
    ui_fmt(sleep_sub, sizeof sleep_sub, "%s", was ? "YOU SLEPT IN YOUR BED" : a);
    if (!was) toast_now(a, "YOU WILL WAKE UP HERE");       /* answer: the dawn card (mobs.c dawn_card) takes the morning's toast */
    (void)b;
}

/* The night passes while the screen is black: sunrise is over when it fades back in. */
static void sleep_tick(void)
{
    if (--sleep_t != SLEEP_FRAMES / 2) return;
    char b[32];
    M.tod = LK_DAY_LEN / 25;
    M.day++;
    season_turn();
    if (M.day == 2) goal(G_NIGHT);
    update_sky();
    if (!night_wake()) {                                   /* no night was kept (creative, nights off): the plain morning; else the dawn card says it */
        ui_fmt(b, sizeof b, "GOOD MORNING! DAY %u", M.day);
        toast_now(b, sleep_sub);
    }
    save_now(false);
}

/* The held coat goes on (the one worn comes off into its slot); its colour shows on the hearts' outline (ui.c). */
static void wear_coat(void)
{
    slot_t *s = held_slot(), old = P.coat;
    P.coat = *s; P.coat.n = 1;
    *s = old;
    P.coat_acc = 0;
    trail(TK_COAT, P.coat.id);
    sfx(SFX_OK);
}

static void use(const hit_t *h, float dx, float dy, float dz, bool sneak)
{
    if (door_press) return;
    int id = held_id();
    if (!(sneak && id)) {                                   /* sneak with something in hand: skip the block, like Minecraft */
        if (h->b == TABLE) { menu_open(SC_INV, ST_TABLE); sfx(SFX_OK); return; }
        if (h->b == FURNACE) { menu_open(SC_INV, ST_FURNACE); sfx(SFX_OK); return; }
        if (h->b == CHEST) {
            int free = 0;
            for (int i = 0; i < INV_N; i++) free += !P.inv[i].n;
            if (free < 4) { door_press = true; toast_now("YOUR BAG IS NEARLY FULL", "MAKE ROOM, THEN OPEN IT"); return; }   /* answer: nothing lost */
            if (set_block(h->x, h->y, h->z, CHEST_OPEN)) loot_chest(h->x, h->y, h->z);
            return;
        }
        if (h->b == CHEST_OPEN) { toast("THIS CHEST IS EMPTY", ""); return; }
        if (h->b == DOOR) { door_use(h->x, h->y, h->z); return; }
        if (h->b == GRAVE) { door_press = true; grave_open(h->x, h->y, h->z); return; }
        if (is_bed(h->b)) { door_press = true; bed_use(h->x, h->y, h->z); return; }
    }
    if (items[id].kind == K_COAT) { wear_coat(); return; }
    if (items[id].kind == K_FOOD && !CREATIVE()) { eat(); return; }
    if (id == I_BUCKET) { scoop(); return; }
    if (id == I_RAFT) { raft_use(); return; }              /* laid on the water the cross rests on */
    if (!h->b || h->b == DOOR) return;                     /* nothing goes against a door (its faces are inside its cell) */
    bool top_face = h->side == 1 && dy < 0;
    if (id == I_HOE && (h->b == GRASS || h->b == DIRT) && get(h->x, h->y + 1, h->z) == AIR && top_face) {
        if (set_block(h->x, h->y, h->z, FARMLAND)) { wear(); sfx(SFX_PLACE); }
        return;
    }
    int qx = h->x, qy = h->y, qz = h->z;                    /* the cell in front of the hit face */
    if (h->side == 0) qx -= dx < 0 ? -1 : 1;
    else if (h->side == 1) qy -= dy < 0 ? -1 : 1;
    else qz -= dz < 0 ? -1 : 1;
    if (qy < 1 || qy >= BUILD_TOP) return;
    int old = get(qx, qy, qz), below = get(qx, qy - 1, qz);
    if (old != AIR && old != WATER) return;
    if (id == I_WATER_BUCKET) {
        if (bucket_used || (old == WATER && water_is_source(qx, qy, qz))) return;
        bucket_used = true;
        if (!set_block(qx, qy, qz, WATER)) { toast("WORLD MEMORY FULL", "CANNOT CHANGE MORE BLOCKS"); return; }
        sfx(SFX_POUR);
        if (!CREATIVE()) swap_held(I_BUCKET);
        return;
    }
    int place = id;
    if (id == I_SEEDS) {
        if (below != FARMLAND) { toast("PLANT SEEDS ON FARMLAND", "USE A HOE ON GRASS FIRST"); return; }   /* answer */
        place = CROP0;
    } else if (items[id].kind != K_BLOCK) return;
    if (place == LOG && h->side != 1) place = h->side == 0 ? LOG_X : LOG_Z;   /* lies along the axis of the face it is put against */
    if (place == BED) place = dx * dx > dz * dz ? (dx > 0 ? BED : BED_NX) : (dz > 0 ? BED_Z : BED_NZ);   /* its head away from you */
    if (place == DOOR) {
        if (!place_door(qx, qy, qz)) return;
        sfx(SFX_PLACE);
        SES.placed++;
        tally_placed(DOOR); trail(TK_PLACE, DOOR);
        if (!CREATIVE()) { slot_t *s = held_slot(); if (--s->n == 0) s->id = 0; }
        return;
    }
    bool plant = place == SAPLING || place == BLOOM || (place >= FLOWER_R && place <= FLOWER_W);
    if ((place == CROP0 || plant || is_bed(place)) && !(bflag[below] & F_SOLID)) return;
    int wall = 0;                                           /* a torch goes on the face aimed at: the floor or that wall */
    if (place == TORCH) {
        if (!top_face) wall = h->side == 0 ? (dx < 0 ? 2 : 1) : h->side == 2 ? (dz < 0 ? 4 : 3) : 0;
        if (wall ? !(bflag[get(qx + (wall == 1) - (wall == 2), qy, qz + (wall == 3) - (wall == 4))] & F_SOLID) : !(bflag[below] & F_SOLID)) return;
    }
    if (plant && below != GRASS && below != DIRT) return;
    if (bflag[place] & F_SOLID) {                           /* would it trap the player? */
        uint8_t *cell = vox_wr(col_of(qx, qz), qy);
        if (!cell) { toast("CAN'T PLACE IT HERE", "THE HIGH AIR IS FULL"); return; }   /* answer */
        int keep = *cell;
        *cell = cell_of(place);
        bool trap = blocked(P.x, P.y, P.z);
        *cell = (uint8_t)keep;
        if (trap) { sfx(SFX_NO); P.swing_t = 10; toast_now("THAT BLOCK WOULD TRAP YOU", "STEP BACK OR AIM AT ANOTHER SPOT"); trail(TK_NOPLACE, id); return; }   /* answer */
    }
    if (!(wall ? set_wall_torch(qx, qy, qz, wall) : set_block(qx, qy, qz, place))) { toast("WORLD MEMORY FULL", "CANNOT CHANGE MORE BLOCKS"); return; }
    sfx_ground(ground_at(place, qx, qy, qz)); sfx_block(place, 2, hash4(qx, qy, qz, 6));
    P.push_t = 10; P.swing_t = 0;                          /* the hand pushes it in */
    if (place == CROP0) SES.seeds++;
    else if (place == SAPLING) SES.saplings++;
    else SES.placed++;
    tally_placed(id); trail(TK_PLACE, id);
    pets_saw_place(place);
    if (!CREATIVE()) { slot_t *s = held_slot(); if (--s->n == 0) s->id = 0; }
    if (place == TORCH) goal(G_TORCH);
}

/* ---------- the game ---------- */

/* Power on lands in the world played last (the first boot, a deleted world or the daily limit: the title). */
static bool boot_world(void)
{
    meta_t m;
    int slot = S.last_slot;
    if (slot < 1 || slot >= SVC_SLOTS || !slot_info(slot, &m) || play_time_up()) return false;
    start_world(slot, -1);                                 /* (arrive_t: the fade-in) */
    return in_world;
}

void game_init(void)
{
    render_init();
    sky_init();
    ui_init();
    audio_init();
    settings_load();
    diary_init();
    frame = entropy = 0;
    if (LK_AUTOSTART) {
        entropy = LK_AUTO_ENTROPY;
#ifdef LK_AUTO_SEED
        chosen_seed = LK_AUTO_SEED;
#endif
#ifdef LK_AUTO_SLOT
        start_world(LK_AUTO_SLOT, LK_AUTO_MODE);           /* (tests) a numbered slot */
#else
        start_world(-1, LK_AUTO_MODE);
#endif
    }
#ifdef LK_DEV
    else if (dev_autostart()) start_world(-1, MODE_SURVIVAL);   /* developer: LK_DEV_START=1 skips the title (./dev.sh play): an unsaved survival world */
#endif
    else if (boot_world()) { /* power on: straight into the world played last, standing where you stopped */ }
    else {
        load_title_world();
        menu_open(SC_TITLE, 0);
    }
}

void game_suspend(void)
{
    if (in_world) diary_end(DE_CLOSED);
    if (in_world) save_now(false);
    settings_save();
    if (in_world) quit_to_title();                         /* the board's screen stays on after the window: the wallpaper, not a world or a menu */
    else menu_open(SC_SEEYA, 0);
}

/* ---------- parents: a daily play-time limit ---------- */

static uint32_t limit_secs(void) { return S.limit_min * 60u + S.bonus_secs; }

static void new_day_check(void)
{
    uint32_t today = svc_today();
    if (today != S.play_day) { S.play_day = today; S.play_secs = 0; S.bonus_secs = 0; }
}

bool play_time_up(void)
{
    new_day_check();
    return S.limit_min && S.play_secs >= limit_secs();
}

static void autosave_tick(void)                            /* once a second in a world */
{
    if (cur_slot <= 0 || save_bad || sleep_t || go_t) return;   /* (a refused save is not tried every second: the next quiet moment of the pause menu tells) */
#ifdef LK_MEASURE
    if (measure_save_due()) {                              /* the measuring build forces five saves through the real path (measure.c) */
        measure_save_begin();
        hal_before_stall();
        measure_save_end(save_auto());                     /* (the autosave's own step: one sector, the rest in the next seconds; save_now drains the whole save, which play's autosave never does) */
        return;
    }
#endif
    if (edits_changes == auto_edits && bag_hash() == auto_bag) { auto_wait = 0; return; }
    auto_wait++;
    if (svc_flash_busy()) return;                          /* (sectors are being programmed, 2 pages a frame: a step writes one sector and finishes none, the next second tries again) */
    bool quiet = frame - busy_f >= (uint32_t)(AUTO_QUIET_S * TARGET_FPS);
    bool dusk = (int)M.tod / TARGET_FPS == night_start() / TARGET_FPS;
    bool hunted = director_tension() >= AUTO_HUNTED;
    /* A save takes erased sectors (a region's parts, the slot's): with none ready each erases one first, ~40 ms on the board. So the
       saves that may wait wait for the pool (svc_flash_ready); the ones with a limit do not: AUTO_MAX_S, AUTO_HUNT_S, a full buffer.
       A save writes one region a second, the slot with the last: the limits start it as many seconds early as regions wait. */
    int lead = edits_dirty_regions(AUTO_MAX_S / 2);
    bool must = (auto_wait + lead >= AUTO_MAX_S && !hunted) || auto_wait + lead >= AUTO_HUNT_S || edits_pressure();
    bool may = (auto_wait >= AUTO_AFTER_S && quiet) || dusk || auto_more;
    if (must || (may && svc_flash_ready() >= AUTO_NEED_SECTORS)) {
        hal_before_stall();                                /* (the sound queue full: the flash stops the chip ~45 ms per sector) */
        if (save_auto()) trail(TK_SAVE, 3);
    }
}

/* Once a second in a world: warn 5 minutes before the limit, then save and rest. */
void play_clock_tick(void)
{
    new_day_check();
    diary_tick();
    MLAP(ML_OTHER);
    autosave_tick();
    MLAP(ML_CLOCK);
    S.play_secs++;
    if (S.play_secs % 120 == 0) settings_save_soon();
    if (!S.limit_min || scr == SC_REST) return;
    if (S.play_secs + 300 == limit_secs()) toast("5 MINUTES OF PLAY LEFT", "FIND A SAFE SPOT");   /* told: the time limit has no body in the world */
    if (S.play_secs >= limit_secs()) {
        save_now(false);
        settings_save();
        diary_end(DE_REST);
        menu_open(SC_REST, 0);
    }
}

/* Stick reading to -1..1 with a dead zone and a curve for fine aiming. */
static float stick(int8_t s)
{
    float v = (float)s * (1.0f / 127);
    float a = v < 0 ? -v : v;
    if (a < 0.12f) return 0;
    a = (a - 0.12f) * (1.0f / 0.88f);
    a = a * (0.35f + 0.65f * a);
    return v < 0 ? -a : a;
}

/* Thin ice (WORLD.md chain 3): river ice holds a walker from about 10 cm, and it thickens with the frost's days
   (Stefan's law); ice new to the cold, the air still within THIN_ICE degrees of freezing, has not got there. Over
   water it creaks under you, cracks, then gives and drops you in: wet through, the cold then works on you fast
   (body.c). The colder, the safer. */
static uint8_t ice_t;
static void step_sound(void)                /* a step or a landing: the block under the feet, in its state */
{
    int x = ffloor(P.x), y = ffloor(P.y - 0.05f), z = ffloor(P.z), sb = get(x, y, z);
    sfx_ground(ground_at(sb, x, y, z)); sfx_step(sb);
}

static int water_depth(void)               /* blocks of water from the feet down */
{
    int x = ffloor(P.x), z = ffloor(P.z), d = 0;
    for (int y = ffloor(P.y); d < 8 && get(x, y, z) == WATER; y--) d++;
    return d;
}

static void thin_ice(void)
{
    int x = ffloor(P.x), y = ffloor(P.y - 0.05f), z = ffloor(P.z);
    if (!P.on_ground || P.flying || get(x, y, z) != ICE || get(x, y - 1, z) != WATER ||
        climate_temp_now(x, z) < T_FREEZE - THIN_ICE * DEG) { ice_t = 0; return; }
    ice_t++;
    if (ice_t == 10 || ice_t == ICE_GIVES * 2 / 3) { sfx_at_pitch(SFX_BREAK_GLASS, -9, P.x, P.y, P.z); fx_break(x, y, z, ICE); }   /* it creaks, then cracks */
    if (ice_t < ICE_GIVES) return;
    ice_t = 0;
    set_block(x, y, z, WATER);
    sfx_at(SFX_SPLASH, P.x, P.y, P.z);
    trail(TK_WILD, WA_ICE);
}

#define HUNGER_FLOOR 2                                     /* an empty stomach takes hp down to this */
static void survival_rules(bool moving)
{
    bool creative = CREATIVE();
    if (P.hurt_t) P.hurt_t--;
    ping_tick();
    thin_ice();
    if (creative) { P.hp = 20; P.food = 20; P.air = 300; return; }
    /* hunger: faster while moving or mining */
    bool peaceful = S.nights == NIGHTS_NONE;
    int hunger = S.nights == NIGHTS_GENTLE ? 2700 : 1800;      /* gentle: slower hunger */
    if (!peaceful && (P.food_t += moving || mine_prog ? 2 : 1) >= hunger) { P.food_t = 0; if (P.food) P.food--; }
    if (P.hp < 20 && (P.food >= 16 || peaceful) && ++P.regen_t >= (peaceful ? 40 : 80)) {
        P.regen_t = 0; P.hp++;
        if (!peaceful) P.food_t += 300;
    }
    if (!peaceful && !P.food && P.hp > HUNGER_FLOOR) {         /* an empty stomach: 1 hp every 4 s (gentle 8 s), down to 2 hp: hunger alone never kills, it makes the night deadly */
        if (++P.starve_t >= (S.nights == NIGHTS_GENTLE ? 8 : 4) * TARGET_FPS) { P.starve_t = 0; player_hurt(1, 0, 0, HC_STARVE); }
    } else P.starve_t = 0;
    /* air */
    if (in_water(EYE)) {
        if (P.air > 0 && 1) P.air--;   /* the bubble helmet: four times as long */
        else if (++P.drown_t >= 30) { P.drown_t = 0; P.hurt_t = 0; player_hurt(2, 0, 0, HC_DROWN); }
    } else if (P.air < 300) P.air = P.air + 5 > 300 ? 300 : P.air + 5;
}

static uint8_t stroke_t;                                    /* frames since the last swim stroke */
static bool  was_wet;                                       /* feet in water last frame: edge for the splash */

void view_eye(eye_t *e)                                    /* the eye the view is drawn from: the title's camera, else the player's */
{
    memset(e, 0, sizeof *e);
    e->th = 0.70f;                                         /* the normal lens: tan of half the view's width */
    if (title_eye(e)) return;                              /* behind the title menus (title.c) */
    e->x = P.x; e->y = P.y + eye_h() + P.bob_y; e->z = P.z; e->yaw = P.yaw; e->pitch = P.pitch;
    int bx, by, bz;
    if (sleeping_at(&bx, &by, &bz)) {                      /* lying down: head on the pillow, looking to the foot; you have not moved */
        int hx, hz; bed_head(get(slept_in[0], slept_in[1], slept_in[2]), &hx, &hz);
        e->x = (float)slept_in[0] + 0.5f + 0.3f * (float)hx; e->y = (float)slept_in[1] + 0.95f; e->z = (float)slept_in[2] + 0.5f + 0.3f * (float)hz;
        e->yaw = atan2f((float)-hz, (float)-hx); e->pitch = 0.05f;
    }
}
static float bob_walk, sneak_dip, land_dip;                 /* the parts of the eye's offset, summed into P.bob_y */

static bool day_save;                                       /* a new day began and its save waits for an erased sector */
static void play_update(const input_t *in)
{
    uint16_t held = in->held, pressed = in->pressed;
    hotbar_tick();
    if (pressed & BTN_START) {
        save_now(false);
        menu_open(SC_PAUSE, 0);
        sfx(SFX_OK);
        return;
    }
    if (pressed & BTN_SELECT) { menu_open(SC_INV, ST_HAND); sfx(SFX_OK); return; }
    if (sleep_t) { sleep_tick(); return; }                  /* asleep: no moving, mining or placing */

    float lx = stick(in->lx), ly = stick(in->ly), rx = stick(in->rx), ry = stick(in->ry);
    float m2 = lx * lx + ly * ly;                            /* a diagonal (W+D, a stick's corner) walks no faster than straight */
    if (m2 > 1) {                                            /* m2 <= 2: 1/sqrt by three Newton steps from 0.7 */
        float r = 0.7f;
        for (int i = 0; i < 3; i++) r *= 1.5f - 0.5f * m2 * r * r;
        lx *= r; ly *= r;
    }
    P.yaw += rx * 0.10f + (float)in->mx * LK_MOUSE_SENS;     /* full stick: ~170 deg/s */
    if (P.yaw > PI_F) P.yaw -= 2 * PI_F;
    if (P.yaw < -PI_F) P.yaw += 2 * PI_F;
    P.pitch += ry * 0.075f - (float)in->my * LK_MOUSE_SENS;
    if (P.pitch > 1.45f) P.pitch = 1.45f;
    if (P.pitch < -1.45f) P.pitch = -1.45f;

    if (pressed & BTN_DOWN) guide_next();                     /* D-pad down: the arrow to the next thing */
    if (pressed & (BTN_Y | BTN_RIGHT)) P.sel = (P.sel + 1) % 9, P.atk_t = 0;   /* a new hand starts its charge over */
    if (pressed & (BTN_X | BTN_LEFT))  P.sel = (P.sel + 8) % 9, P.atk_t = 0;
    if ((pressed & BTN_A) && CREATIVE()) {         /* double-tap jump toggles flight, as in Minecraft */
        static uint32_t last_jump = 0;
        if (last_jump && frame - last_jump <= 10) { P.flying = !P.flying; P.vy = 0; last_jump = 0; }
        else last_jump = frame;
    }

    /* movement */
    bool water = in_water(0.0f) || in_water(0.4f), sneak = (held & (BTN_B | BTN_SNEAK)) && !P.flying;
    float speed = 0.143f;                                      /* 4.3 blocks/s, Minecraft walking */
    if (P.flying) { }                                          /* flight is walking speed (4.3 blocks/s): the world streams in no faster than a walker's, which the Pico's update can carry (PICO.md) */
    else if (raft.on == RAFT_RIDING) speed *= RAFT_K;          /* on the raft: twice the walk (more streams in too slowly, TRIED.md) */
    else if (water) speed *= 0.47f;                            /* ~2 blocks/s swimming */
    else if (sneak) speed *= 0.3f;
    if (P.on_ground && !water && !P.flying && snow_at(ffloor(P.x), ffloor(P.z)) && sky_at(ffloor(P.x), ffloor(P.y), ffloor(P.z)) == 0)
        speed *= 0.8f;                                         /* snow on open ground: a fifth slower, as walking in 20 cm of it */
    float fx = fcos(P.yaw), fz = fsin(P.yaw);
    float tx = (fx * ly - fz * lx) * speed, tz = (fz * ly + fx * lx) * speed;
    bool moving = tx != 0 || tz != 0;
    bool was_ground = P.on_ground;
    if (raft.on == RAFT_RIDING && !P.flying) { raft_ride(tx, tz); bob_walk *= 0.7f; } else {
    if (water && moving && !P.flying && ++stroke_t >= 22) {   /* a stroke every 0.75 s: arms through the surface, or a muffled push under it */
        stroke_t = 0;
        sfx_water(water_depth(), speed / 0.143f, in_water(EYE)); sfx(SFX_SWIM);
    } else if (!water) stroke_t = 0;
    if (water && !P.flying) {                                   /* the current carries you: ~1.4 blocks a second, as in Minecraft */
        float cx, cz;
        current(&cx, &cz);
        tx += cx * 0.047f; tz += cz * 0.047f;
    }
    /* momentum: ease the velocity toward the stick; less grip in the air, a little less in water */
    bool ice = P.on_ground && !water && bmat[get(ffloor(P.x), ffloor(P.y - 0.05f), ffloor(P.z))] == MAT_ICE;
    float k = P.flying ? 0.3f : water ? 0.138f :        /* water: Minecraft keeps 80% per tick */
              ice ? 0.074f :                            /* ice: Minecraft keeps 0.98 x 0.91 = 89% a tick (93% a frame), pushes as much less: the same pace, slow to start and stop */
              P.on_ground || P.hop ? 0.7f : 0.061f;   /* air: Minecraft keeps 91% of its speed per 50 ms tick */
    P.vx += (tx - P.vx) * k;
    P.vz += (tz - P.vz) * k;
    if (!moving && P.vx * P.vx + P.vz * P.vz < 1e-5f) P.vx = P.vz = 0;
    if (P.vx != 0 || P.vz != 0) {
        int m = slide(P.vx, P.vz, P.on_ground || water || in_water(0.0f), sneak);
        if (!P.hop) {                                           /* a wall stops that axis dead; a hop keeps pushing */
            if (P.vx != 0 && !(m & 1)) P.vx = 0;
            if (P.vz != 0 && !(m & 2)) P.vz = 0;
        }
    }

    if (P.flying) P.vy = (held & BTN_A) ? 0.2f : (held & (BTN_B | BTN_SNEAK)) ? -0.2f : 0;
    else if (water) {
        P.vy = P.vy * 0.862f - 0.0023f;                         /* Minecraft: 80% kept and -0.005 per tick -> sinks ~0.5 blocks/s */
        if (held & BTN_A) P.vy += 0.0184f;                      /* jump = swim up, +0.04 per tick -> ~3.5 blocks/s */
        else if (sneak) P.vy -= 0.0184f;                        /* sneak = dive */
    } else {
        if ((held & BTN_A) && P.on_ground) P.vy = JUMP_V;
        P.vy -= 0.032f;
        if (P.vy < -0.8f) P.vy = -0.8f;
    }
    if (P.on_ground && !P.hop) {                               /* walking: a step every 11 frames at full pace, the eye dips with each */
        float sp = (P.vx < 0 ? -P.vx : P.vx), sz = (P.vz < 0 ? -P.vz : P.vz);
        sp = (sz > sp ? sz : sp) * (1.0f / 0.143f);
        if (sp > 1.0f) sp = 1.0f;
        if (sp > 0.05f && !water && !P.flying) {
            float before = P.bob;
            P.bob += PI_F / 11.0f * sp;
            if ((int)(P.bob * (1.0f / PI_F)) != (int)(before * (1.0f / PI_F))) step_sound();
            if (P.bob > 2 * PI_F * 8) P.bob -= 2 * PI_F * 8;
        }
        float s = fsin(P.bob);
        bob_walk = S.motion ? 0 : -0.05f * sp * (s < 0 ? -s : s);   /* VIEW MOTION: CALM holds the eye level */
    } else bob_walk *= 0.7f;
    if (P.vy != 0 && blocked(P.x, P.y + P.vy, P.z)) {
        if (P.vy < 0) {
            P.y = (float)(ffloor(P.y + P.vy) + 1); P.on_ground = true;
            if (!blocked(P.x, P.y - 0.5f, P.z)) P.y -= 0.5f;       /* only a bed (half a block) is under the feet */
            if (P.vy < -0.2f && !P.flying) {                     /* landing weight: the eye drops, then recovers; the ground answers */
                land_dip = P.vy * 0.3f;
                step_sound();
            }
        }
        P.vy = 0;
    } else if (P.vy != 0) {
        P.y += P.vy;
        P.on_ground = false;
    } else P.on_ground = blocked(P.x, P.y - 0.05f, P.z);
    if (P.on_ground) P.hop = false;
    }
    sneak_dip += ((sneak && P.on_ground ? -0.3f : 0.0f) - sneak_dip) * 0.3f;   /* sneaking lowers the eye */
    land_dip *= 0.75f;
    step_dip = step_dip < -0.01f ? step_dip * 0.55f : 0;      /* Minecraft keeps 40% per 50 ms tick: the eye catches up in about 0.15 s */
    P.bob_y = bob_walk + sneak_dip + land_dip + step_dip;
    if (P.y > (float)(WH - 4)) { P.y = (float)(WH - 4); P.vy = 0; }   /* keep the eye below WH */
    /* entering water: a splash (louder the further you fell) and the eye dips with the weight of it */
    bool wet_now = in_water(0.0f);
    if (wet_now && !was_wet && !P.flying) {
        float fell = P.fall_top - P.y;
        if (fell < 0) fell = 0;
        sfx_water(water_depth(), fell / 6.0f, false);    /* deeper water, bigger bubbles; a faster entry, more of them */
        sfx(fell > 1.5f ? SFX_SPLASH : SFX_WADE);
        land_dip = -(0.05f + 0.05f * fell);
        if (land_dip < -0.25f) land_dip = -0.25f;
    }
    was_wet = wet_now;
    /* fall damage: more than 3 blocks, water and flying break the fall */
    if (P.on_ground || water || P.flying) {
        if (!was_ground && P.on_ground && !water && !P.flying && P.fall_top - P.y > 3.5f)
            player_hurt((int)(P.fall_top - P.y - 3.0f), 0, 0, HC_FALL);
        P.fall_top = P.y;
    } else if (P.y > P.fall_top) P.fall_top = P.y;

    if (P.x < -BORDER_XZ) P.x = -BORDER_XZ;
    if (P.x > BORDER_XZ) P.x = BORDER_XZ;
    if (P.z < -BORDER_XZ) P.z = -BORDER_XZ;
    if (P.z > BORDER_XZ) P.z = BORDER_XZ;
    world_stream(P.x, P.z);

    /* aim */
    float cp = fcos(P.pitch), dx = fcos(P.yaw) * cp, dy = fsin(P.pitch), dz = fsin(P.yaw) * cp;
    hit_t h;
    pick(REACH, &h);
    float bdist = h.b ? (float)h.t / ONE : 99.0f, mdist;
    int mob = mob_aimed(3.5f, &mdist);
    if (mob >= 0 && mdist > bdist) mob = -1;
    int amob = mob >= 0 && mobs[mob].pet ? -1 : mob;           /* a pet in the crosshair never stops you mining */
    if (h.b && amob < 0) { tgt_x = h.x; tgt_y = h.y; tgt_z = h.z; } else tgt_y = -1;
    aim_use = h.b && amob < 0 && (h.b == TABLE || h.b == FURNACE || h.b == CHEST || h.b == DOOR || is_bed(h.b));

#ifdef LK_COOP
    { uint16_t u = coop_press(pressed, held, dx, dy, dz, bdist); pressed &= (uint16_t)~u; held &= (uint16_t)~u; }
#endif
    if (raft_press(false, pressed & BTN_R, dx, dy, dz)) pressed &= (uint16_t)~BTN_R;   /* the break key at the raft takes it up */

    /* break / attack */
    if (P.swing_t) P.swing_t--;
    if (P.push_t) P.push_t--;
    if (P.eat_t) P.eat_t--;
    if (P.act_t) P.act_t--;
    if (P.atk_t < 255) P.atk_t++;
    int new_crack = 0;
    if (held & BTN_R) {
        if (amob >= 0) {                                   /* a press swings now; held, it waits for full charge */
            if ((pressed & BTN_R) || P.atk_t >= weapon_charge(held_id())) {
                bool full = P.atk_t >= weapon_charge(held_id());
                mob_hit(mob, hit_damage(held_id(), P.atk_t), dx, dz);
                if (items[held_id()].kind >= K_PICK && items[held_id()].kind != K_COAT) wear();
                tally_swing(full);
                P.swing_t = 10; P.atk_t = 0;
            }
            mine_y = -1; mine_prog = 0;
        } else if (h.b == GRAVE) {                             /* no digging: it opens at once, no tool wears */
            if (!grave_hit) grave_open(h.x, h.y, h.z);
            grave_hit = true;
            mine_y = -1; mine_prog = 0;
        } else if (h.b && (pressed & BTN_R) && worm_take(h.x, h.y, h.z)) {   /* a worm up on it: picked up, the block untouched */
            give(I_WORM, 1);
            P.swing_t = 10; mine_y = -1; mine_prog = 0;
        } else if (h.b && (pressed & BTN_R) && small_frog_take(h.x, h.y, h.z)) {   /* a frog on its bank, come up to by sneaking: taken */
            give(I_FROG, 1);
            P.swing_t = 10; mine_y = -1; mine_prog = 0;
        } else if (h.b && (pressed & BTN_R) && crayfish_take(h.x, h.y, h.z)) {   /* a crayfish by its stone in the shallows: taken by hand */
            give(I_CRAYFISH, 1);
            P.swing_t = 10; mine_y = -1; mine_prog = 0;
        } else if (h.b) {
            if (CREATIVE()) {
                if (!P.act_t && h.b != BEDROCK) { break_block(h.x, h.y, h.z, h.b, false); P.act_t = 6; }
            } else {
                if (h.x != mine_x || h.y != mine_y || h.z != mine_z) {
                    mine_x = h.x; mine_y = h.y; mine_z = h.z; mine_prog = 0;
                    mine_need = break_frames(h.b, held_id(), &mine_drop);
                }
                if (mine_need) {
                    if (mine_prog++ % 6 == 0) { sfx_ground(ground_at(h.b, h.x, h.y, h.z)); sfx_block(h.b, 0, frame); }
                    new_crack = 1 + mine_prog * 5 / mine_need;
                    if (new_crack > 5) new_crack = 5;
                    if (mine_prog >= mine_need) {
                        static uint8_t crumbled;            /* the answer once a visit per kind: stone, coal, iron, gem */
                        int ck = h.b == STONE ? 0 : h.b == COAL_ORE ? 1 : h.b == IRON_ORE ? 2 : h.b == GEM_ORE ? 3 : -1;
                        if (!mine_drop && ck >= 0 && !CREATIVE() && !(crumbled >> ck & 1)) {
                            crumbled |= (uint8_t)(1 << ck);
                            toast_now("IT CRUMBLED TO NOTHING", "A BETTER PICKAXE SAVES IT");   /* answer: a pick too weak */
                        }
                        break_block(h.x, h.y, h.z, h.b, mine_drop);
                        mine_y = -1; mine_prog = 0; new_crack = 0;
                    }
                }
            }
        } else if (pressed & BTN_R) {                       /* a miss: the hand swings and the charge starts over, so the bar shows it */
            sfx(SFX_SWING); tally_miss();
            P.swing_t = 10; P.atk_t = 0;
        }
    } else { mine_y = -1; mine_prog = 0; grave_hit = false; }
    crack_stage = new_crack;

    /* use / place; on a creature: feed, tame, sit / follow */
    if (held & BTN_L) {
        if (pressed & BTN_L) use_t = 0;
        if (raft_press(pressed & BTN_L, false, dx, dy, dz)) {}   /* the raft: get in or out */
        else if (held_id() == I_ROD && fish_use(pressed & BTN_L, true, aim_use || mob >= 0)) {}   /* a rod: cast, strike, reel */
        else if (mob >= 0) { if (pressed & BTN_L) mob_use(mob, held_id()); }
        else if (use_t-- <= 0) { use(&h, dx, dy, dz, held & (BTN_B | BTN_SNEAK)); use_t = 7; }
        if ((pressed & BTN_L) && !P.push_t && !P.eat_t) P.swing_t = 10;   /* any other use (open, take, feed, cast): a swing */
    } else use_t = 0, bucket_used = door_press = false;
    int hid = held_id();                                       /* a torch in the hand lights the way */
    held_light(hid < NBLOCK && (bflag[hid] & F_LIGHT), ffloor(P.x), ffloor(P.y + 1.0f), ffloor(P.z));
    if (scr != SC_PLAY) return;                                /* a menu opened */

    survival_rules(moving);
    MLAP(ML_PLAYER);
    if (scr != SC_PLAY) return;
    mobs_update(frame);
    MLAP(ML_MOBS);
    if (scr != SC_PLAY) return;
    world_tick(frame);
    MLAP(ML_WTICK);
    if (frame % 15 == 0) guide_tick();
    climate_tick(frame);
    storm_tick(frame);
    sky_tick(frame);
    bees_tick();
    food_signs_tick();
    stuck_tick();
    apple_set(M.day * 24 + M.tod / (LK_DAY_LEN / 24));
    MLAP(ML_WTHR);
    small_tick(frame);
    MLAP(ML_SMALL);
    signs_tick(frame);
    MLAP(ML_SIGNS);
    dens_tick(frame);
    MLAP(ML_DENS);
    fish_tick(frame, held_id() == I_ROD);
    fx_tick();
    if (frame % 45 == 0 && (int)M.tod >= night_start() && near_new_year(1, 0)) {      /* New Year's night: bursts of light over the player */
        static const uint16_t c[4] = {0xF9A6, 0xFEA0, 0x5E7F, 0x87F0};
        uint32_t k = frame / 45;
        fx_gift(P.x + (float)(int)(k * 7u % 11u) - 5.0f, P.y + 5.0f + (float)(k % 3u), P.z + (float)(int)(k * 5u % 13u) - 6.0f, c[k % 4u]);
    }
    MLAP(ML_FISH);
    if (scr != SC_PLAY) return;

    /* the clock */
    M.frames++;
    if (++M.tod >= LK_DAY_LEN) {
        M.tod = 0; M.day++;
        season_turn();
        if (M.day == 2 && P.hp > 0) goal(G_NIGHT);
        day_save = true;                                    /* (the dawn save waits for an erased sector: day_save_flush) */
    }
    update_sky();
}

static void day_save_flush(void)                            /* every frame */
{
    static uint32_t wait;
    if (!day_save) return;
    if (cur_slot <= 0) { day_save = false; return; }
    if (svc_flash_ready() < AUTO_NEED_SECTORS && ++wait < AUTO_MAX_S * TARGET_FPS) return;   /* (at most AUTO_MAX_S: as an autosave) */
    if (svc_flash_busy()) return;                           /* (one step at a time, one sector each) */
    wait = 0;
    uint32_t c0 = save_count;
    if (!save_auto()) { day_save = false; return; }         /* (a refusal is told by save_auto) */
    if (save_count != c0) {                                 /* the slot went with the last region */
        day_save = false;
        char b[24];
        ui_fmt(b, sizeof b, "DAY %u", M.day);
        toast(b, "GAME SAVED");
    }
}

void game_job(void) { climate_job(true); world_job(); climate_job(false); }

void game_update(const input_t *in)
{
    input_t k = *in;                       /* keyboard Q / R: the pad's L / R in menus, nothing in play */
    const uint16_t keys = BTN_KEY_L | BTN_KEY_R;
    if (scr == SC_INV && in->kbm) {        /* the inventory: a click is not trash or sort, only Q / R are */
        k.held &= (uint16_t)~(BTN_L | BTN_R); k.pressed &= (uint16_t)~(BTN_L | BTN_R);
    }
    if (scr != SC_PLAY) {
        k.held |= (uint16_t)((in->held & BTN_KEY_L ? BTN_L : 0) | (in->held & BTN_KEY_R ? BTN_R : 0));
        k.pressed |= (uint16_t)((in->pressed & BTN_KEY_L ? BTN_L : 0) | (in->pressed & BTN_KEY_R ? BTN_R : 0));
    }
    k.held &= (uint16_t)~keys; k.pressed &= (uint16_t)~keys;
    in = &k;
    MLAP_BEGIN();
    world_job_apply();                     /* (the columns the last frame's job made) */
    frame++;
#ifdef LK_DEV
    dev_frame();
#endif
#ifdef LK_COOP
    coop_tick();
#endif
#ifdef LK_AUTO_TICK
    LK_AUTO_TICK;                          /* (tests, scenes.sh) any statements each update, with `frame` and `in` */
#endif
    diary_input(in);
    ui_kbm = in->kbm;
    entropy = entropy * 31u + in->held + (uint32_t)(uint8_t)in->lx * 7u + (uint32_t)(uint8_t)in->rx * 13u + frame;
    if (go_t == 1 && go_slot != GO_QUIT && go_mode >= 0) {      /* black: the start's search (13M instructions on the Pico) runs in pieces, not as one stalled frame */
        if (!go_prep) { land_set(go_mode); chosen_seed = start_seed(go_mode); world_reset(chosen_seed); go_prep = true; }
    }
    if (in->held || (in->lx > 15 || in->lx < -15) || (in->ly > 15 || in->ly < -15) || (in->rx > 15 || in->rx < -15) || (in->ry > 15 || in->ry < -15)) busy_f = frame;   /* (a stick's drift stays inside 12% of its range, stick()'s dead zone) */
    if (in_world && !go_t && (in->held & BTN_START)) { if (++start_hold == START_OFF_F) game_suspend(); }   /* START held 2 s: off. Saved, the wallpaper up, safe to unplug */
    else start_hold = 0;
    if (go_t) { if (!go_prep || world_spawn_step(SPAWN_B)) { if (--go_t == 0) { if (go_slot == GO_QUIT) quit_to_title(); else start_world(go_slot, go_mode); } } }   /* (the menu waits, its press answered) */
    else if (scr == SC_PLAY) play_update(in);
    else menu_update(in);
    MLAP(ML_OTHER);
    if (in_world && frame % TARGET_FPS == 0) play_clock_tick();
    MLAP(ML_CLOCK);                                         /* (the clock's once-a-second work: diary, the autosave) */
    diary_flush(false);                                    /* (a periodic record's stores, one a frame: diary.c) */
    settings_flush();
    MLAP(ML_FLUSH);
    if (scr == SC_PLAY) day_save_flush();
    MLAP(ML_CLOCK);
    shown_tick();
    render_season(season_shown());
    render_wet(climate_ground_wet());
    title_tick();
    toast_tick();
    mood_tick();
    menu_tick();
    if (arrive_t && (scr == SC_PLAY || !in_world)) arrive_t--;   /* (held, like the mood, under a menu in a world) */
    MLAP(ML_OTHER);
    if ((save_new || set_new) && arrive_t <= ARRIVE_F / 2) {
        if (set_new) settings_save_soon();
        set_new = false;
        static uint32_t save_new_wait;                      /* the new world's first save waits for the pool (nothing is in it to lose), at most AUTO_MAX_S */
        if (save_new && (svc_flash_ready() >= AUTO_NEED_SECTORS || ++save_new_wait >= AUTO_MAX_S * TARGET_FPS)) {
            save_now(false);
            save_new = false;
            save_new_wait = 0;
        }
    }
    MLAP(ML_CLOCK);
    audio_fade(screen_fade());                             /* the sound goes dark and comes back with the picture */
    music_tick(mood.night, season_shown());
    ambience_tick(frame);
    MLAP(ML_AUDIO);
#ifdef GAME_CORES
    /* The update's last step: from here a host may run game_job on the other core while game_plan runs (game.h). The shared climate caches are
     * filled now, before the job starts; then only the job writes them (climate_overlap). */
    if (in_world) climate_warm(ffloor(P.x), ffloor(P.z));
    climate_overlap(true);
    MLAP(ML_WARM);
#endif
#ifdef LK_JOB_TRAP
    plan_phase = 1;
#endif
}

/* ---------- rendering ---------- */

typedef struct {
    float x, y, z, yaw, pitch, th;
    uint32_t ver, mobs, held;
    int sky_S, crack, tx, ty, tz, hurt, sleep, mood, charge, use;
    uint32_t water;                        /* moving water in view: its texture step */
    uint32_t beams;                        /* the pillars in the sky */
    uint32_t fx;                           /* bits of broken blocks in the air */
    uint32_t sky;                          /* the moon's place, a falling star */
    int season;
    uint16_t skyc;
    uint8_t gov;                           /* the governor's level */
    uint8_t fog;                           /* the fog's end (render.c far_fog) */
    uint32_t ph;                           /* the far view's grid */
} vsig_t;

static vsig_t shown_v;
static uint32_t shown_hud, shown_toast, shown_menu, shown_guide;
#ifdef LK_DEV
static uint32_t shown_dev;                 /* the developer readout (dev.c) */
#endif
static int shown_scr = -1;
static rect_t shown_rect;                  /* the menu panel last drawn */
static rect_t shown_grect;                 /* the guide's marker last drawn (it moves every frame while turning: its old place is redrawn too) */
static bool shown_ingame;                  /* ... and whether the world was under it (menu_in_game) */

static void make_vsig(vsig_t *v)
{
    eye_t e;
    view_eye(&e);
    memset(v, 0, sizeof *v);
    rect_t tb;
    if (!title_band(&tb)) { v->x = e.x; v->y = e.y; v->z = e.z; v->yaw = e.yaw; v->pitch = e.pitch; v->th = e.th; }   /* (the title's turn is drawn a band a frame, not by a view change) */
    v->gov = gov_lvl;
#if LK_FAR
    v->gov |= gov_far << 7;                                  /* (the far view on or off, and any change of its grid) */
    v->ph = far_ver;
    v->fog = far_fog;                                        /* (the fog's end moves a block at a time while the far view comes or goes) */
#endif
    v->ver = world_ver; v->mobs = mobs_sig();
#ifdef LK_COOP
    v->mobs ^= coop_sig();
#endif
    v->held = hl_ver; v->sky_S = sky_S; v->crack = crack_stage;
    v->mood = mood.cave | mood.tense << 8;
    v->tx = tgt_x; v->ty = tgt_y; v->tz = tgt_z; v->skyc = sky_col;
    v->hurt = scr == SC_PLAY ? P.hurt_t : 0;
    v->charge = charge_bar();                                /* the bar under the cross fills in the view */
    v->use = aim_use;                                        /* the use mark round the cross */
    v->sleep = sleep_t | arrive_t << 16 | go_t << 24;
    v->water = render_water_sig();
    v->beams = climate_plume_sig() * 977u;
    v->fx = (scr == SC_PLAY ? ping_sig() * 1033u : 0u) ^ fx_sig() ^ weather_sig() * 31u ^ small_sig() * 131u ^ signs_sig() * 257u ^ fish_sig() * 521u ^ raft_sig() * 1039u;
    if (fish_line(&(float){0}, &(float){0}, &(float){0}, &(float){0}, &(float){0})) v->fx ^= hand_sig() * 1031u;   /* the line runs from the rod in hand */
    v->season = (season_shown() + (climate_ground_wet() >> 5 << 6)) ^ (int)(apple_sig() << 9);   /* (the wet ground darkens in 8 steps; the ripe apples shown) */
    v->sky = sky_sig();
}

static uint32_t hud_sig(void)
{
    uint32_t h = 2166136261u;
    int out, cap = director_danger(&out);
    uint32_t v[11] = {(uint32_t)(cap * 16 + out) /* the danger number */, (uint32_t)P.hp, (uint32_t)P.food, (uint32_t)(P.air < 300 ? (P.air + 29) / 30 : 11), (uint32_t)P.sel, name_sig(), M.mode,
                      M.mode == MODE_DAILY ? M.frames / TARGET_FPS : 0 /* the race clock */, gain_sig(),
                      (uint32_t)P.hurt_t, hand_sig() ^ (uint32_t)hunger_bob() << 20 ^ (P.coat.n ? (uint32_t)(P.coat.id | 90 * P.coat.dur / tool_max(P.coat.id) << 8) * 40503u : 0u) /* the coat worn: its colour and line */};
    for (int i = 0; i < 11; i++) h = (h ^ v[i]) * 16777619u;
    const uint8_t *p = (const uint8_t *)P.inv;
    for (size_t i = 0; i < 9 * sizeof(slot_t); i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

static void remember(void)
{
    make_vsig(&shown_v);
    shown_hud = hud_sig(); shown_toast = toast_sig(); shown_menu = menu_sig(); shown_guide = guide_sig(); shown_grect = guide_rect(); shown_scr = scr;
#ifdef LK_DEV
    shown_dev = dev_sig();
#endif
    shown_rect = menu_panel();
    shown_ingame = menu_in_game();
}

static const rect_t FULL = {0, 0, SCREEN_W, SCREEN_H};

#ifdef GAME_CORES
static int snap_fade;                     /* screen_fade() as the frame started: it reads scr too, which core 0 sets to the closing panel's for a moment */
static bool snap_play, snap_world;         /* scr == SC_PLAY, menu_in_game() as the frame started (game_serial_rect): core 0 sets scr to the closing panel's for a moment as it draws it, so core 1 reads these */
#else
#define snap_play false
#define snap_world false
#define snap_fade 0
#endif
/* View rows y0..y1 (all the view's width) and the overlays inside clip. */
static void draw_band(uint16_t *fb, int y0, int y1, rect_t clip)
{
    rect_t band = {VX, (int16_t)y0, LK_VIEW_W, (int16_t)(y1 - y0)};
    cam_setup();
    render_rows(fb, y0, y1);
    if (in_world) view_boat(fb, y0, y1);
    view_weather(fb, y0, y1);
    if ((CORE ? snap_play : scr == SC_PLAY) && P.hurt_t) view_hurt(fb, y0, y1, P.hurt_t * 2);   /* fades over the 10 frames */
    if (CORE ? snap_play : scr == SC_PLAY) view_pings(fb, y0, y1);   /* where a sound that says "act" came from (render.c) */
    int fade = sleep_t;                                     /* sleeping: through black */
    if (fade) view_fade(fb, y0, y1, sleep_fade());
    if (!in_world) title_dim(fb, y0, y1);
    if (CORE ? snap_world : menu_in_game()) { ui_set_clip(rect_clip(band, clip)); ui_overlays(fb); }
    ui_set_clip(FULL);
}

static bool rect_inside(rect_t a, rect_t b) { return a.x >= b.x && a.y >= b.y && a.x + a.w <= b.x + b.w && a.y + a.h <= b.y + b.h; }

#ifdef GAME_CORES
static rect_t serial_mr;                   /* the menu's rectangle this frame (game_serial_rect) */
/* menu_rect builds the menu's lines (into variables all strips share): core 1 must not ask, it is told. */
static rect_t draw_menu_rect(void) { return CORE ? serial_mr : menu_panel(); }
#else
static rect_t draw_menu_rect(void) { return menu_panel(); }
#endif

/* The whole screen's brightness 0..32: out to black when a world (or the title) is asked for, in again as it comes up (menus, HUD and all). */
static int screen_fade(void)
{
    int k = go_t ? go_t * 32 / GO_F : arrive_t && (scr == SC_PLAY || !in_world) ? (ARRIVE_F - arrive_t) * 32 / ARRIVE_F : 32;   /* (the album's live world coming back: black till it is in, no half-made picture) */
    return k * k * (96 - 2 * k) >> 10;                     /* smooth-step */
}

/* What a full redraw puts inside clip (a dirty rect, or a strip of one). */
void game_draw(uint16_t *fb, rect_t clip)
{
    clip = rect_clip(clip, FULL);
    if (rect_empty(clip)) return;
    rect_t mr = draw_menu_rect();
    if (rect_empty(mr) || !rect_inside(clip, mr)) {       /* else the opaque panel covers it all */
        ui_set_clip(clip);
        if (LK_VIEW_W < SCREEN_W || LK_VIEW_H < SCREEN_H) kit_letterbox(fb);
        rect_t v = rect_clip(clip, (rect_t){VX, VY, LK_VIEW_W, LK_VIEW_H});
        if (!rect_empty(v)) draw_band(fb, v.y, v.y + v.h, clip);
        ui_set_clip(clip);
        menu_backdrop(fb);
    }
    rect_t m = rect_clip(mr, clip);
    if (!rect_empty(m)) {
        ui_set_clip(m); menu_render(fb);
        if (menu_fade() < 32) ui_dim(fb, m, menu_fade());   /* a panel comes up over a few frames, not at once */
    }
    int sf = CORE ? snap_fade : screen_fade();
    if (sf < 32) ui_dim(fb, clip, sf);
    ui_set_clip(FULL);
}

void game_render_full(uint16_t *fb)
{
    render_frame(true);
    game_draw(fb, FULL);
}

/* Which rectangles change this frame. */
/* One more dirty rectangle; past MAX_DIRTY the two rectangles whose bounding box adds the fewest extra pixels join (not the new one
   and the last: a pin far from a toast made a view-sized rectangle, 37.6 ms of bus, headless-lk seed 1 frame 2557). */
static void add_rect(dirty_t *d, rect_t r)
{
    if (d->n < MAX_DIRTY) { d->r[d->n++] = r; return; }
    rect_t all[MAX_DIRTY + 1];
    memcpy(all, d->r, sizeof(rect_t) * MAX_DIRTY);
    all[MAX_DIRTY] = r;
    int bi = 0, bj = 1, best = 0x7fffffff;
    for (int i = 0; i <= MAX_DIRTY; i++)
        for (int j = i + 1; j <= MAX_DIRTY; j++) {
            rect_t a = all[i], b = all[j];
            int x0 = a.x < b.x ? a.x : b.x, y0 = a.y < b.y ? a.y : b.y;
            int x1 = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w, y1 = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
            int extra = (x1 - x0) * (y1 - y0) - a.w * a.h - b.w * b.h;
            if (extra < best) { best = extra; bi = i; bj = j; }
        }
    rect_t a = all[bi], b = all[bj];
    int x0 = a.x < b.x ? a.x : b.x, y0 = a.y < b.y ? a.y : b.y;
    int x1 = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w, y1 = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
    all[bi] = (rect_t){(int16_t)x0, (int16_t)y0, (int16_t)(x1 - x0), (int16_t)(y1 - y0)};
    all[bj] = all[MAX_DIRTY];
    memcpy(d->r, all, sizeof(rect_t) * MAX_DIRTY);
}

/* The parts of b outside m, as up to four rectangles (above, below, left, right of m). */
static void push_outside(dirty_t *d, rect_t b, rect_t m)
{
    if (rect_empty(m) || rect_empty(rect_clip(b, m))) { add_rect(d, b); return; }
    int bx1 = b.x + b.w, by1 = b.y + b.h, mx1 = m.x + m.w, my1 = m.y + m.h;
    int ty = m.y > b.y ? (m.y < by1 ? m.y : by1) : b.y, by = my1 < by1 ? (my1 > b.y ? my1 : b.y) : by1;   /* m's rows inside b */
    if (ty > b.y) add_rect(d, (rect_t){b.x, b.y, b.w, (int16_t)(ty - b.y)});
    if (by < by1) add_rect(d, (rect_t){b.x, (int16_t)by, b.w, (int16_t)(by1 - by)});
    if (by > ty && m.x > b.x) add_rect(d, (rect_t){b.x, (int16_t)ty, (int16_t)(m.x - b.x), (int16_t)(by - ty)});
    if (by > ty && mx1 < bx1) add_rect(d, (rect_t){(int16_t)mx1, (int16_t)ty, (int16_t)(bx1 - mx1), (int16_t)(by - ty)});
}

void game_plan(dirty_t *dirty)
{
    dirty->n = 0;
    render_gov_step();
    rect_t mr = menu_panel();
    vsig_t v;
    make_vsig(&v);
    bool whole = true;
    bool moved = scr != shown_scr || memcmp(&mr, &shown_rect, sizeof mr) != 0;
    bool over = moved && !(scr == SC_PLAY && rect_empty(mr)) && menu_in_game() && shown_ingame && memcmp(&v, &shown_v, sizeof v) == 0;   /* the same screen's panel over an unchanged world (a screen change still draws all: some change goes unseen by the view's signature, marches frame 727) */
    static int planned_sf = 32;                      /* last frame's screen brightness: the frame it ends redraws all too */
    int sf = screen_fade();
    bool fading = sf < 32 || planned_sf < 32;
    planned_sf = sf;
    if (fading || (moved && !over))     /* screen or panel changed, or the whole screen fading: everything */
        add_rect(dirty, FULL);
    else if (memcmp(&v, &shown_v, sizeof v) != 0)   /* the view moved: in play, the title's, or behind a menu (a hunter by your body) */
        add_rect(dirty, (rect_t){VX, VY, LK_VIEW_W, LK_VIEW_H});   /* the whole view */
    else {
        whole = false;
        if (over) {                                  /* the world the old panel hid and the new one does not: its edge strips only (a closing panel gives back a ring a frame) */
            int ring0 = dirty->n;
            rect_t o = shown_rect, n = rect_empty(mr) ? (rect_t){o.x, o.y, 0, 0} : mr;
            if (rect_empty(mr)) { if (!rect_empty(o)) dirty->r[dirty->n++] = o; }
            else if (!rect_empty(o)) {
                int ox1 = o.x + o.w, oy1 = o.y + o.h, nx1 = n.x + n.w, ny1 = n.y + n.h;
                int ty = n.y < o.y ? o.y : n.y > oy1 ? oy1 : n.y, by = ny1 > oy1 ? oy1 : ny1 < o.y ? o.y : ny1;   /* n's rows inside o */
                if (ty > o.y) add_rect(dirty, (rect_t){o.x, o.y, o.w, (int16_t)(ty - o.y)});
                if (by < oy1) add_rect(dirty, (rect_t){o.x, (int16_t)by, o.w, (int16_t)(oy1 - by)});
                if (by > ty && n.x > o.x) add_rect(dirty, (rect_t){o.x, (int16_t)ty, (int16_t)(n.x - o.x), (int16_t)(by - ty)});
                if (by > ty && nx1 < ox1) add_rect(dirty, (rect_t){(int16_t)nx1, (int16_t)ty, (int16_t)(ox1 - nx1), (int16_t)(by - ty)});
            }
            int ring1 = dirty->n;
            if (!rect_empty(mr)) add_rect(dirty, mr);   /* (opaque: it covers itself) */
            if (scr != shown_scr) {                  /* (the marker, old and new place: only what the panel does not cover) */
                push_outside(dirty, (rect_t){VX, 44, LK_VIEW_W, 48}, mr);   /* (the old chip band, kept: marches frame 727 shows a flower sway the view signature misses there) */
                if (!rect_empty(shown_grect)) push_outside(dirty, shown_grect, mr);
                rect_t gn = guide_rect();
                if (!rect_empty(gn)) push_outside(dirty, gn, mr);
            }
            int world = 0;                           /* strips cost ~10 times a full view's march per pixel (rays for far rows, a setup a rect): past ~10% of the view, the view in one go is cheaper (79 M insns against 37 M) */
            for (int i = ring0; i < ring1; i++) world += dirty->r[i].w * dirty->r[i].h;
            if (scr != shown_scr && scr != SC_PLAY && world > LK_VIEW_W * LK_VIEW_H / 10) { dirty->n = 0; dirty->r[dirty->n++] = (rect_t){VX, VY, LK_VIEW_W, LK_VIEW_H}; whole = true; }
        }
        if (hud_sig() != shown_hud) {
            push_outside(dirty, (rect_t){VX, HUD_TOP, LK_VIEW_W, VY + LK_VIEW_H - HUD_TOP}, mr);
            push_outside(dirty, HAND_BOX, mr);
        }
        if (toast_sig() != shown_toast) push_outside(dirty, (rect_t){VX, VY, LK_VIEW_W, TOAST_H + 4}, mr);
        if (guide_sig() != shown_guide) {            /* the marker moved, changed or went: both its old and its new place */
            rect_t gn = guide_rect();
            if (!rect_empty(shown_grect)) push_outside(dirty, shown_grect, mr);
            if (!rect_empty(gn)) push_outside(dirty, gn, mr);
        }
#ifdef LK_DEV
        if (dev_sig() != shown_dev) push_outside(dirty, dev_rect(), mr);
#endif
        if (!over && !rect_empty(mr) && menu_sig() != shown_menu) add_rect(dirty, mr);
    }
    rect_t tb;
    if (!whole && title_band(&tb)) add_rect(dirty, tb);   /* the title: the next band of the turning view */
    const int rh = render_row_h();
    for (int i = 0; i < dirty->n; i++) {             /* whole rows of cells (render.c smooth_view) */
        rect_t *r = &dirty->r[i];
        int y0 = VY + (r->y - VY) / rh * rh, y1 = VY + (r->y - VY + r->h + rh - 1) / rh * rh;
        if (rect_empty(*r) || r->y < VY) continue;
        if (y1 > VY + LK_VIEW_H) y1 = VY + LK_VIEW_H;
        r->y = (int16_t)y0; r->h = (int16_t)(y1 - y0);
    }
    for (int i = 0; i < dirty->n; i++)               /* rectangles that overlap go out as one: no pixel on the bus twice */
        for (int j = i + 1; j < dirty->n; j++) {
            rect_t a = dirty->r[i], b = dirty->r[j];
            if (rect_empty(rect_clip(a, b))) continue;
            int x0 = a.x < b.x ? a.x : b.x, y0 = a.y < b.y ? a.y : b.y;
            int x1 = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w, y1 = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
            rect_t m = {(int16_t)x0, (int16_t)y0, (int16_t)(x1 - x0), (int16_t)(y1 - y0)};
            /* only when the one rectangle costs no more than the two: its pixels on the bus, and its world (a rectangle
               the opaque panel covers marches none, one sticking out marches all of it, panel included) */
            if (m.w * m.h > a.w * a.h + b.w * b.h) continue;
            if (!rect_empty(mr) && !rect_inside(m, mr) && (rect_inside(a, mr) ? 0 : a.w * a.h) + (rect_inside(b, mr) ? 0 : b.w * b.h) < m.w * m.h) continue;
            dirty->r[i] = (rect_t){(int16_t)x0, (int16_t)y0, (int16_t)(x1 - x0), (int16_t)(y1 - y0)};
            dirty->r[j--] = dirty->r[--dirty->n];
            i--; break;
        }
    if (!world_loading()) render_frame(whole);             /* (the sun map reads the world) */
#ifdef LK_JOB_TRAP
    plan_phase = 0;
#endif
}

#ifdef GAME_CORES
/* What only core 0 draws: a menu (its lines are built as it is drawn, into variables all strips share). The camera
   is set up here, once, so neither core does it. */
rect_t game_serial_rect(void)
{
    serial_mr = menu_panel();
    snap_play = scr == SC_PLAY; snap_world = menu_in_game(); snap_fade = screen_fade();
    cam_setup();
    return serial_mr;
}
#endif

/* Every part of every rectangle is out. */
void game_drawn(void)
{
    climate_overlap(false);
    remember();
}

void game_render(uint16_t *fb, dirty_t *dirty)
{
    game_plan(dirty);
    for (int i = 0; i < dirty->n; i++) game_draw(fb, dirty->r[i]);
    game_drawn();
}
