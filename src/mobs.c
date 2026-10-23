/*
 * mobs.c - creatures. Glooms (hostile) appear where it is dark (light level
 * 0-1: night outside, caves, unlit rooms) and walk at the player; sunlight
 * burns them. Boars and Bunnies (passive) appear on grass in daylight and
 * wander; boars flee when hit and drop meat, bunnies just hop away.
 *
 * Pets: two treats a boar likes (apple, wheat) or a bunny likes (seeds,
 * flowers) make it a pet. A pet gets a name and a hat, follows the player or
 * waits (use it to switch), cannot be hurt and is never lost: it lives in the
 * world's save (M.pets), and a mob stands for it while it is near. At most
 * MAX_MOBS mobs are near the player; far wild ones despawn.
 *
 * A killed mob does not vanish at once: for DIE_T frames it stays red, still
 * slides with the blow and falls, squashes flat, then goes up in a puff.
 */
#include "lightkeep.h"

mob_t mobs[MAX_MOBS];
bool gloom_ways = true;                    /* tests turn it off to compare with the straight chase (build/ways) */
bool wild_rest = true;

#define FLEE_FIRE 10                                       /* a grazer runs from a fire this many blocks off */

void mobs_clear(void) { memset(mobs, 0, sizeof mobs); }

const char *mob_name(int type) { return type == MOB_GLOOM ? "GLOOM" : type == MOB_BOAR ? "BOAR" : type == MOB_OWL ? "OWL" : type == MOB_FOX ? "FOX" : "BUNNY"; }

void pet_name(const pet_t *p, char *out)
{
    int n = 0;
    while (n < 8 && p->name[n]) { out[n] = p->name[n]; n++; }
    while (n > 0 && out[n - 1] == ' ') n--;
    out[n] = 0;
    if (!n) ui_fmt(out, 9, "%s", mob_name(p->type));
}

bool mob_old(const mob_t *m) { return m->pad4 == 2 && !m->pet && (m->type == MOB_BUNNY || m->type == MOB_BOAR); }
bool mob_young(const mob_t *m) { return m->pad4 == 1 && !m->pet && (m->type == MOB_BUNNY || m->type == MOB_BOAR); }
static int gene_of(const mob_t *m) { return m->pet ? pet_gene(&M.pets[m->pet - 1]) : m->gene; }   /* a pet's: from its name */
static int home_of(const mob_t *m) { return m->pet ? kind_typical(m->type) : m->home | m->body << 8; }   /* kinds.c's home: with the body it was born with */
static int plan_of(const mob_t *m) { return kind_body(m->type, gene_of(m), home_of(m)); }   /* its body plan: one of its land's kinds (kinds.c) */

/* Its call, mood semitones off: a wild one's (or a pet's) from its body and land (kinds.c, kind_voice), the hopper's
   squeak, the rooter's grunt, the fox's bark; anything else as it was. */
int mobs_calls;                                                /* calls made (tests: build/walk hears them) */
static void call(const mob_t *m, int mood)
{
    mobs_calls++;
    if (!kind_drawn(m->type)) { sfx_at_pitch(m->type == MOB_GLOOM ? SFX_MOB_HURT : SFX_OINK, mood, m->x, m->y + 0.5f, m->z); return; }
    int open, semi = kind_voice(m->type, gene_of(m), home_of(m), mob_young(m), &open);
    sfx_voice(m->type == MOB_BUNNY ? SFX_SQUEAK : m->type == MOB_FOX ? SFX_YIP : SFX_OINK, semi + mood, open, m->x, m->y + 0.5f, m->z);
}

static float mob_w(const mob_t *m)                             /* half width: a wild one's from its genes (kinds.c) */
{
    float bw = 0.75f, bh;
    if (kind_drawn(m->type)) kind_size(m->type, gene_of(m), home_of(m), &bw, &bh);
    float w = m->type == MOB_GLOOM ? 0.3f : kind_drawn(m->type) ? (bw * 0.32f < 0.42f ? bw * 0.32f : 0.42f) : 0.25f;
    return w * (mob_young(m) ? YOUNG_K : 1.0f);
}
static float mob_h(const mob_t *m)
{
    float bw, bh = 0.7f;
    if (kind_drawn(m->type)) kind_size(m->type, gene_of(m), home_of(m), &bw, &bh);
    return (m->type == MOB_GLOOM ? 1.8f : m->type == MOB_OWL ? 0.6f : bh * 0.8f) * (mob_young(m) ? YOUNG_K : 1.0f);
}

/* ---------- sun stones: where they are (the edit table), looked up again when the world changes ---------- */
#define NSUN 16
static int16_t sun_xz[NSUN][2];
static int nsun;
static uint32_t sun_ver = ~0u;

bool sun_near(float x, float z, int r)
{
    if (sun_ver != world_ver) {
        sun_ver = world_ver;
        nsun = 0;
        for (int i = 0; i < nedits && nsun < NSUN; i++)
            if (edits[i].b == SUNSTONE && in_window(edit_x(&edits[i]), edit_z(&edits[i]))) { sun_xz[nsun][0] = edit_x(&edits[i]); sun_xz[nsun][1] = edit_z(&edits[i]); nsun++; }
    }
    for (int i = 0; i < nsun; i++) {
        float dx = (float)sun_xz[i][0] + 0.5f - x, dz = (float)sun_xz[i][1] + 0.5f - z;
        if (dx * dx + dz * dz < (float)(r * r)) return true;
    }
    return false;
}

static bool mob_blocked(const mob_t *m, float x, float y, float z) { return box_blocked(x, y, z, mob_w(m), mob_h(m)); }

/* Is a live mob in this box (a door closing, or one placed)? */
bool mobs_in_box(float x0, float y0, float z0, float x1, float y1, float z1)
{
    for (int i = 0; i < MAX_MOBS; i++) {
        const mob_t *m = &mobs[i];
        if (!m->type || m->dying) continue;
        float r = mob_w(m);
        if (m->x - r < x1 && m->x + r > x0 && m->z - r < z1 && m->z + r > z0 && m->y < y1 && m->y + mob_h(m) > y0) return true;
    }
    return false;
}

/* A door closing on pets: each pet in its slab (x0..x1, z0..z1) steps out across it, to the
   player's side (px, pz) when there is room, else the other. False when anything else is in it
   or a pet has nowhere to go: then the door stays as it is. */
bool mobs_clear_door(float x0, float y0, float z0, float x1, float y1, float z1, float px, float pz)
{
    bool ax = x1 - x0 < z1 - z0;                           /* the slab is thin across x */
    for (int i = 0; i < MAX_MOBS; i++) {
        mob_t *m = &mobs[i];
        if (!m->type || m->dying) continue;
        float r = mob_w(m);
        if (!(m->x - r < x1 && m->x + r > x0 && m->z - r < z1 && m->z + r > z0 && m->y < y1 && m->y + mob_h(m) > y0)) continue;
        if (!m->pet) return false;
        float lo = (ax ? x0 : z0) - r - 0.02f, hi = (ax ? x1 : z1) + r + 0.02f;
        float first = (ax ? px : pz) < (ax ? x0 + x1 : z0 + z1) * 0.5f ? lo : hi, other = first == lo ? hi : lo;
        float c = !mob_blocked(m, ax ? first : m->x, m->y, ax ? m->z : first) ? first
                : !mob_blocked(m, ax ? other : m->x, m->y, ax ? m->z : other) ? other : -1e9f;
        if (c == -1e9f) return false;
        if (ax) m->x = c; else m->z = c;
    }
    return true;
}

static void mob_walk(mob_t *m, float dx, float dz, bool ground, bool wet)
{
    if (dx == 0 && dz == 0) return;
    if (!mob_blocked(m, m->x + dx, m->y, m->z + dz)) { m->x += dx; m->z += dz; return; }
    float up = wet ? (float)(ffloor(m->y) + 2) : m->y + 1.0f;  /* swimming: onto a bank a block above the water */
    if ((ground || wet) && !mob_blocked(m, m->x + dx, up, m->z + dz) && !mob_blocked(m, m->x, up, m->z))
        m->vy = wet ? 0.38f : 0.3f;                          /* hop up one block */
}

static float isqrt_f(float a)                                 /* 1/sqrt, two Newton steps */
{
    union { float f; uint32_t i; } u = {a};
    u.i = 0x5f3759dfu - (u.i >> 1);
    float y = u.f;
    y = y * (1.5f - 0.5f * a * y * y);
    return y * (1.5f - 0.5f * a * y * y);
}

static bool standable(int x, int y, int z)
{
    return y > 0 && y + 1 < WH && (bflag[get(x, y - 1, z)] & F_SOLID) &&
           !(bflag[get(x, y, z)] & F_SOLID) && get(x, y, z) != WATER && get(x, y, z) != DOOR &&
           !(bflag[get(x, y + 1, z)] & F_SOLID) && get(x, y + 1, z) != DOOR;   /* never in a doorway */
}

/* ---------- the night's pacing (a director, as Left 4 Dead's, RimWorld's storytellers) ----------
 * Tension 0..10000 builds (a calm night peaks in ~3 minutes for a weak player, ~1 for a strong one) while nothing happens in the dark (faster when you are strong: full
 * hearts, a good sword), and drops when something does: a Gloom defeated (a breather), a hit taken
 * (more), a death (all of it, then a calm). How many Glooms may be out follows it, from one to the
 * setting's most: nights come in waves with pauses between, not a flat stream, and a player who
 * keeps losing gets room to breathe. */
#define TMAX 10000
static int tension = 3000, calm_t;

void director_event(int what)              /* 0 a Gloom defeated, 1 hurt, 2 died */
{
    static const int drop[3] = {600, 1500, TMAX};          /* a win: a breather; a hit: real relief */
    tension -= drop[what];
    if (tension < 0) tension = 0;
    if (what == 2) calm_t = 2 * 60 * TARGET_FPS;           /* two minutes without new ones */
}

int director_cap(int most)
{
    if (calm_t) return 0;
    int c = 1 + (most - 1) * tension / TMAX;
    return c < 1 ? 1 : c;
}

void director_step(int rate)               /* a frame: calm runs out, tension builds at rate (0: daylight) */
{
    if (calm_t) calm_t--;
    tension += rate;
    if (tension > TMAX) tension = TMAX;
}

/* The most a night may send: more the farther the player is from a hub (spawn, a lit light, a keep). */
static int night_most(void) { return (S.nights == NIGHTS_GENTLE ? 2 : 5) + keep_danger_add(P.x, P.z) + (climate_wet() >= SHELTER_RAIN) - (mood.night ? moon_light() : 0); }   /* a rainy night: no moon or stars, one more; a full moon one fewer, a new moon one more */

static uint8_t wave_log = 255;              /* the grazers' wave last logged (TK_WILD) */
static bool rain_night;                    /* the last frame was a rainy night (TK_WILD's once a night) */
static int8_t moon_night;                  /* the last frame's night moon (moon_light; TK_WILD's once a night) */
static bool dark;                          /* last frame: tension was building where the player stands */

static void director_tick(void)
{
    bool day = !mood.night && sky_at(ffloor(P.x), ffloor(P.y + 1.0f), ffloor(P.z)) == 0;   /* daylight in the open: nothing builds */
    int held = P.inv[P.sel].n ? P.inv[P.sel].id : 0, rate = 2;
    if (P.hp >= 18) rate++;
    if (items[held].kind == K_SWORD) rate += items[held].tier;
    dark = !day;
    director_step(day ? 0 : rate);
}

int director_tension(void) { return tension; }

/* The HUD's danger number: Glooms out now and how many the night may send (the director's own cap);
   0 where none can come. Shown, not hidden: a loss should trace back to a choice the player saw. */
int director_danger(int *out)
{
    *out = 0;
    if (!dark || S.nights == NIGHTS_NONE) return 0;
    for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type == MOB_GLOOM && !mobs[i].pet && !mobs[i].dying && !mobs[i].room && !mobs[i].pad4) (*out)++;   /* a dungeon's own are not the night's */
    if (keep_watched(P.x, P.z)) return 0;                  /* a WATCH's light: none come */
    return calm_t ? 0 : director_cap(night_most());
}

/* The food chain: grazers (bunnies, boars) grow on the plants and are eaten by hunters (owls), who grow on them;
   how many there are is the living land's (eco.c): its rules near you, its climate's settled year far off. */
int wave_hold = -1;

int wild_grazers(int x, int z) { return wave_hold >= 0 ? wave_hold : eco_count(x, z, EK_GRAZER); }
int wild_hunters(int x, int z) { return wave_hold >= 0 ? wave_hold : eco_count(x, z, EK_HUNTER); }

/* Out by the hour (ALIVE.md step 9): grazers are crepuscular, most out from dawn to 2.5 hours after and from 2.5 hours
   before dusk (the day's clock: dawn at 0, dusk at night_start(), 13 hours between), easing to WILD_NOON by 4.5 hours
   after dawn (roe deer peak at dawn and dusk: Ensing 2014, Bonnot 2020; rabbits and hares come out at dusk). Per 256.
   At night only the moon brings them out (spawn halves it). */
int wild_hour(void)
{
    int t = (int)M.tod, set = night_start(), h = set / 13;
    if (t < h * 5 / 2 || t >= set - h * 5 / 2) return 256;
    if (t < h * 9 / 2) return 256 - (256 - WILD_NOON) * (t - h * 5 / 2) / (2 * h);
    return WILD_NOON;
}

/* Groups out near you (ALIVE.md step 9): the model's lambda, groups in the seen area, WILD_LAMBDA at the usual
   grazers (128) at dawn, by the wave and the hour; winter 0.7 of it at the same numbers (the year's own fall is the
   wave's); dice 0-255 rounds a part-group up as often as it is part, so the groups out average lambda */
int wild_cap(int season, int grazers, bool land, bool rain, int hour, int dice)
{
    int sf = season == WINTER ? 7 : 10;
    int cap = (int)(((int64_t)WILD_LAMBDA * grazers * hour * sf + (int64_t)dice * 327680) / 83886080);
    cap += (land ? 1 : 0) - rain;                          /* a woken land: one more; the rain: one fewer */
    return cap < 0 ? 0 : cap;
}

static bool graze_on(int b) { return b == GRASS || b == SNOW; }   /* grazers stand on grass, and on the snow over it */

/* ---------- the slots, by need (LIFE.md 4.1) ---------- */
/* Out of your sight: you in a cave or a dungeon sees none out in the open; else far, or off to the side or behind. */
bool mob_unseen(const mob_t *o)
{
    int ps = sky_at(ffloor(P.x), ffloor(P.y + 1.0f), ffloor(P.z));
    float dx = o->x - P.x, dz = o->z - P.z, d2 = dx * dx + dz * dz, fx = fcos(P.yaw), fz = fsin(P.yaw);
    bool deep = ps != 0 && (P.y < SEA - 4 || ps > SKY_R);
    return deep || d2 > 16.0f * 16.0f || (d2 > 6.0f * 6.0f && (dx * fx + dz * fz < 0 || (dx * fx + dz * fz) * (dx * fx + dz * fz) < 0.09f * d2));
}

static bool mob_grazer(const mob_t *m) { return (m->type == MOB_BUNNY || m->type == MOB_BOAR) && !m->pet && !m->pad3; }

int mob_need(const mob_t *m)
{
    if (m->pet) return MN_PET;
    if (m->room || m->pad3 || (m->type == MOB_GLOOM && m->pad4)) return MN_GUARD;   /* a vault's, a march's, a ruin's */
    if (m->type == MOB_GLOOM || m->type == MOB_FOX) return MN_HUNTER;
    return (m->pad0 & 64) ? MN_COVER : mob_unseen(m) ? MN_FAR : MN_SEEN;
}

int mob_slot(int need)
{
    int lo = -1, ln = need;
    float ld = 0;
    for (int i = 0; i < MAX_MOBS; i++) if (!mobs[i].type) return i;
    for (int i = 0; i < MAX_MOBS; i++) {
        const mob_t *m = &mobs[i];
        if (m->dying) continue;                                   /* (gone in a moment anyway) */
        int n = mob_need(m);
        float dx = m->x - P.x, dz = m->z - P.z, d2 = dx * dx + dz * dz;
        if (n < ln || (n == ln && lo >= 0 && d2 > ld)) { lo = i; ln = n; ld = d2; }
    }
    if (lo < 0) return -1;
    mob_t *v = &mobs[lo];
    int how = need << 1 | ln << 4;
    if (mob_unseen(v)) { trail(TK_SLOT, how); v->type = 0; return lo; }   /* out of sight: it is gone, as if it had walked off */
    if (mob_grazer(v) && !(v->pad0 & 64)) { v->pad0 |= 64; trail(TK_SLOT, how | 1); }   /* in sight: it walks off, and is taken once it is out of it */
    return -1;
}

/* A hunter comes out where its cell has hunters: one at a time, most at dusk and dawn, when foxes hunt; at the usual
   count about one in three minutes near you (a spawn's try every 40 frames, a third of them for the wild). */
static bool spawn_fox(mob_t *m, int x, int y, int z, uint32_t r)
{
    for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type == MOB_FOX && !mobs[i].pet) return false;
    int h = wild_hunters(x, z) * FOX_RATE / 128, dusk = sky_S >= 2 && sky_S <= 5;
    r = hash4((int)r, x, z, 77);                               /* its own draw: spawn's r has chosen the place */
    if ((int)(r & 1023) >= (dusk ? h * 3 : h) || get(x, y - 1, z) != GRASS || !standable(x, y, z)) return false;
    memset(m, 0, sizeof *m);
    int gk = eco_trait(x, z, EK_HUNTER, hash4((int)r, x, z, 93));
    m->type = MOB_FOX; m->hp = (int8_t)kind_hp(MOB_FOX, gk & 255); m->gene = (uint8_t)gk; m->home = (uint8_t)kind_home(x, z);
    m->body = (uint8_t)(1 + kind_trait_in(MOB_FOX, m->gene, m->home, eco_body(x, z, 2)));   /* one of its cell's kinds as they are now */
    m->x = (float)x + 0.5f; m->y = (float)y; m->z = (float)z + 0.5f;
    return true;
}

/* A den's hunter (dens.c, LIFE.md 10): in winter it lies asleep a few blocks inside its cave (pad0 bit 4), in spring it is out at the mouth, hungry.
   Put in the world only as you come within 14 blocks of the den, one at a time; bit 8 marks it, 16 met (trail), 32 woken. It wakes as you walk up (2.5 blocks, 1.2 if you creep). */
static bool den_spawn(int free_i)
{
    den_t d;
    if (!den_wanted(&d)) return false;
    for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type == MOB_FOX && (mobs[i].pad0 & 8) && !mobs[i].pet) return false;
    if (free_i < 0 && (free_i = mob_slot(MN_HUNTER)) < 0) return false;   /* (a hunter that finds the slots full takes the lowest need's) */
    mob_t *m = &mobs[free_i];
    float bx, by, bz;
    int st = den_state(&d);
    if (st == DS_ASLEEP) den_bed(&d, &bx, &by, &bz); else { bx = (float)d.x + 0.5f; by = (float)d.y; bz = (float)d.z + 0.5f; }
    memset(m, 0, sizeof *m);
    m->type = MOB_FOX; m->hp = (int8_t)kind_hp(MOB_FOX, d.t); m->gene = d.t; m->home = (uint8_t)kind_home(d.x, d.z);
    m->body = (uint8_t)(1 + kind_trait_in(MOB_FOX, m->gene, m->home, eco_body(d.x, d.z, 2)));
    m->x = bx; m->y = by; m->z = bz;
    m->pad0 = (uint8_t)(8 | (st == DS_ASLEEP ? 4 : 0));
    den_filled(&d);
    return true;
}

static void give_hunter(const mob_t *h)
{
    int k = mob_slot(MN_HUNTER);
    if (k >= 0) mobs[k] = *h;
}

static void spawn(uint32_t frame)
{
    int nh = 0, np = 0, free_i = -1;
    for (int i = 0; i < MAX_MOBS; i++) {
        if (!mobs[i].type) { if (free_i < 0) free_i = i; continue; }
        if (mobs[i].pet) continue;
        if (mobs[i].type == MOB_GLOOM) nh++; else np++;
    }
    mob_t spare;                                                /* slots full: a hunter is made here, then given a slot by need */
    bool full = free_i < 0;
    if (den_spawn(free_i)) return;                              /* (a den's hunter took a slot) */
    uint32_t r = hash4((int)frame, 7, 11, 91);
    float a = (float)(r & 1023) * (2 * PI_F / 1024), d = 12.0f + (float)((r >> 10) % 13);   /* 12-24 blocks: out where a herd is seen grazing before it sees you */
    int x = ffloor(P.x + fcos(a) * d), z = ffloor(P.z + fsin(a) * d);
    if (!in_window(x, z)) return;
    bool hostile = (r >> 14) % 3 != 0, land = land_stage(x, z) >= 0;
    mob_t *m = full ? &spare : &mobs[free_i];
    if (hostile) {
        int cap = director_cap(night_most());
        if (S.nights != NIGHTS_NONE && nh < cap && !sun_near((float)x + 0.5f, (float)z + 0.5f, 12) &&   /* a sun stone keeps them away, */
            !keep_watched((float)x, (float)z))                                                                                       /* and a WATCH's light */
            for (int y = (int)((r >> 16) % (unsigned)(top > 2 ? top : 2)); y > 0; y--)
                if (standable(x, y, z) && light_at(x, y, z) <= 1 && vault_room_in(x, y, z) < 0 && ruin_in(x, y, z) < 0) {   /* a vault's rooms hold only their own */
                    memset(m, 0, sizeof *m);
                    m->type = MOB_GLOOM; m->hp = 20;
                    m->x = (float)x + 0.5f; m->y = (float)y; m->z = (float)z + 0.5f;
                    if (full) give_hunter(&spare);
                    return;
                }
        if (mood.night && (!land || !((r >> 26) & 1))) return;   /* by day (no Gloom in the open) or in a woken land: a try for a grazer */
    }
    int y = colh[col_of(x, z)], ssn = season_now();
    if (spawn_fox(m, x, y, z, r)) { if (full) give_hunter(&spare); return; }
    int g = wild_grazers(x, z), cap = wild_cap(ssn, g, land, climate_wet() >= SHELTER_RAIN, wild_hour(), (int)(hash4((int)frame, 3, 17, 95) & 255));
    bool moonlit = mood.night && moon_light() > 0;        /* fewer Glooms out: the grazers come out by a full moon, half as many */
    if (moonlit) cap /= 2;
    int ps = sky_at(ffloor(P.x), ffloor(P.y + 1.0f), ffloor(P.z));
    bool deep = ps != 0 && (P.y < SEA - 4 || ps > SKY_R);   /* you in a cave or a dungeon: none out to be seen, and their room is the dark's */
    if (deep) cap = 0;
    int ng = 0;                                            /* groups out: a wild grazer more than 5 blocks from every one before it */
    for (int i = 0; i < MAX_MOBS; i++) {
        const mob_t *o = &mobs[i];
        if ((o->type != MOB_BUNNY && o->type != MOB_BOAR) || o->pet || o->dying) continue;
        bool alone = true;
        for (int j = 0; j < i && alone; j++) {
            const mob_t *q = &mobs[j];
            alone = !((q->type == MOB_BUNNY || q->type == MOB_BOAR) && !q->pet && !q->dying && (q->x - o->x) * (q->x - o->x) + (q->z - o->z) * (q->z - o->z) < 25.0f);
        }
        ng += alone;
    }
    if (ng > cap && wild_rest) {                                        /* more out than the hour holds: one goes to rest in cover, out of your sight */
        int far = -1; float fd = 0;
        for (int i = 0; i < MAX_MOBS; i++) {
            const mob_t *o = &mobs[i];
            float dx = o->x - P.x, dz = o->z - P.z, d2 = dx * dx + dz * dz;
            if (mob_grazer(o) && !o->dying && mob_unseen(o) && d2 > fd) far = i, fd = d2;
        }
        if (far >= 0) { trail(TK_WILD, WA_SHELTER | mobs[far].type << 3 | 64); mobs[far].type = 0; }
        return;
    }
    if (full) return;                                                   /* (a grazer takes only a free slot) */
    if (ng >= cap || np >= MAX_MOBS - 2 || (sky_S < 2 && !moonlit) || !graze_on(get(x, y - 1, z)) || !standable(x, y, z)) return;   /* room for a fox and a Gloom */
    memset(m, 0, sizeof *m);
    int gk = eco_trait(x, z, EK_GRAZER, hash4((int)frame, x, z, 92)) & 255;   /* one of the cell's two kinds, by heads: its mass makes it what it is */
    m->type = (uint8_t)kind_type(gk); m->hp = (int8_t)kind_hp(m->type, gk);
    m->gene = (uint8_t)gk; m->home = (uint8_t)kind_home(x, z);
    m->body = (uint8_t)(1 + kind_trait_in(m->type, gk, m->home, eco_body(x, z, m->type == MOB_BUNNY ? 0 : 1)));
    m->x = (float)x + 0.5f; m->y = (float)y; m->z = (float)z + 0.5f;
    int herd = kind_herd(gk, m->home), joined = 0;
    for (int k = herd - 1, j = 0; k > 0 && j < MAX_MOBS && np + 1 < MAX_MOBS - 2; k--) {   /* the big ones of open land: a herd */
        while (j < MAX_MOBS && (mobs[j].type || j == free_i)) j++;
        int hx = x + (k & 1 ? 2 : -2), hz = z + (k & 2 ? 2 : -1), hy = colh_at(hx, hz);
        if (j >= MAX_MOBS || !in_window(hx, hz) || !graze_on(get(hx, hy - 1, hz)) || !standable(hx, hy, hz)) break;
        mobs[j] = *m; mobs[j].x = (float)hx + 0.5f; mobs[j].y = (float)hy; mobs[j].z = (float)hz + 0.5f;
        mobs[j].gene = (uint8_t)(gk + (int)(hash4((int)frame, k, j, 94) % 9) - 4);
        np++; joined++;
    }
    if (joined) trail(TK_HERD, (1 + joined) | (gk >> 5) << 3);
    /* born in spring (one mother in two), a few in summer, none in autumn or winter: a young one at her side */
    uint32_t q = hash4((int)frame, 13, 5, 91) % 4;
    if (!(ssn == SPRING ? q < (g > 160 ? 1 : 2) : ssn == SUMMER && q == 0) ||   /* many grazers: the grass is thin, fewer young */ np + 1 >= MAX_MOBS - 2 || !graze_on(get(x + 1, y - 1, z)) || !standable(x + 1, y, z)) return;
    for (int j = 0; j < MAX_MOBS; j++) if (!mobs[j].type && j != free_i) {
        mob_t *c = &mobs[j];
        memset(c, 0, sizeof *c);
        c->type = m->type; c->hp = 4; c->pad4 = 1; c->pad1 = (uint8_t)(free_i + 1);   /* pad1: its mother */
        c->gene = m->gene; c->home = m->home; c->body = m->body;
        c->x = m->x + 0.9f; c->y = m->y; c->z = m->z;
        trail(TK_LIFE, LF_YOUNG | c->type << 3);
        return;
    }
}

/* a wild one's year, once a minute: the young grow up by autumn; a grown one grows old (grey, slow, resting more:
   as old animals do), most in winter, and an old one dies of it within minutes, lying down slowly, not a kill's squash */
/* An owl hunts where its prey is: over a burn the grazers have left (its ground bare earth, 3 of 8 spots round the
   tree or more) it is silent until the grass and the grazers are back. */
bool wild_burnt(int x, int z)
{
    static const int8_t o[8][2] = {{-6, -6}, {0, -6}, {6, -6}, {-6, 0}, {6, 0}, {-6, 6}, {0, 6}, {6, 6}};
    int bare = 0;
    for (int k = 0; k < 8; k++) {
        int bx = x + o[k][0], bz = z + o[k][1];
        int y = in_window(bx, bz) ? colh_at(bx, bz) - 1 : 0, b = y > 0 ? get(bx, y, bz) : AIR;
        bare += b == DIRT || b == LAMP;
    }
    return bare >= 3;
}

static void wild_year(uint32_t frame)
{
    int ssn = season_now(), g = wild_grazers(ffloor(P.x), ffloor(P.z)), lv = g < 96 ? 0 : g < 160 ? 1 : 2;
    if (lv != wave_log) { if (wave_log != 255) trail(TK_WILD, WA_WAVE | lv << 3); wave_log = (uint8_t)lv; }
    uint32_t r = hash4((int)frame, 17, 3, 99);            /* a hunter at night: an owl hoots from a tree, more when they are many */
    if (mood.night && (int)(r & 255) < wild_hunters(ffloor(P.x), ffloor(P.z)) / 2) {
        float a = (float)(r >> 8 & 1023) * (2 * PI_F / 1024);
        int x = ffloor(P.x + fcos(a) * 10.0f), z = ffloor(P.z + fsin(a) * 10.0f), y = in_window(x, z) ? colh_at(x, z) : 0;
        if (y > 0 && get(x, y - 1, z) == LEAVES && !wild_burnt(x, z)) mobs_calls++, sfx_at(SFX_HOOT, (float)x + 0.5f, (float)y, (float)z + 0.5f);
    }
    for (int i = 0; i < MAX_MOBS; i++) {
        mob_t *m = &mobs[i];
        if (m->pet || m->dying || (m->type != MOB_BUNNY && m->type != MOB_BOAR)) continue;
        if (mob_young(m)) { if (ssn >= AUTUMN) m->pad4 = 0; continue; }
        if (mob_old(m)) {
            if (hash4((int)frame, i, 3, 98) % (ssn == WINTER ? OLD_DIE / 2 : OLD_DIE) == 0) {
                m->dying = DIE_OLD_T; m->mx = m->mz = 0;
                call(m, -7);                           /* a low, last sound */
                trail(TK_LIFE, LF_DIED | m->type << 3);
            }
        } else if (hash4((int)frame, i, 3, 97) % (ssn == WINTER ? DIE_WINTER : DIE_YEAR) == 0) {
            m->pad4 = 2;
            trail(TK_LIFE, LF_OLD | m->type << 3);
        }
    }
}

static void kill(mob_t *m, bool by_player)
{
    if (by_player && m->type == MOB_BOAR) {
        int n = wild_meat(hash4(ffloor(m->x), 0, ffloor(m->z), 93)) >> mob_young(m), got = n ? n - inv_add(I_RAW_MEAT, n) : 0;
        char a[24];
        ui_fmt(a, sizeof a, "+%d %s", got, items[I_RAW_MEAT].name);
        if (!n) toast("NO MEAT ON THIS ONE", "YOU CARRY PLENTY OF FOOD");   /* the stock is high: the wild gives less */
        else toast(got ? a : "INVENTORY FULL", got < n ? "SOME MEAT WAS LOST" : NULL);
        tally_wild(n > 0);
        if (got) food_got(FS_MEAT);
        eco_killed(ffloor(m->x), ffloor(m->z), EK_GRAZER, m->gene);
    }
    if (by_player && m->type == MOB_FOX) {                  /* one hunter fewer in its cell: its grazers grow */
        eco_killed(ffloor(m->x), ffloor(m->z), EK_HUNTER, m->gene);
        tally_kill(MOB_FOX); trail(TK_KILL, MOB_FOX);
    }
    if (by_player && m->type == MOB_GLOOM) {
        director_event(0);
        album_find(AL_MOB, MOB_GLOOM);
        SES.kills++;
        tally_kill(MOB_GLOOM); trail(TK_KILL, MOB_GLOOM);
        if (++M.kills >= 5) goal(G_KILL);
    }
    if (m->room) { vault_killed(m->room); m->room = 0; }
    if (m->pad3) { if (by_player) siege_killed(m); m->pad3 = 0; }
    if (m->pad4 && m->type == MOB_GLOOM) { if (by_player) ruin_killed(); m->pad4 = 0; }   /* a ruin's room: its kills kept */   /* nothing respawns: the vault keeps the count */
    if (m->type == MOB_GLOOM) sfx_at(SFX_VANISH, m->x, m->y + 0.5f, m->z); else call(m, 0);   /* a hare caught screams (its own voice) */
    m->dying = DIE_T;
}

void mob_hit(int i, int dmg, float dx, float dz)
{
    mob_t *m = &mobs[i];
    m->kx = dx * 0.35f; m->kz = dz * 0.35f; m->vy = 0.22f;
    if (m->pet) { m->kx = m->kz = 0; m->vy = 0.15f; sfx_at(SFX_BOOP, m->x, m->y + 0.5f, m->z); return; }   /* pets: a boop */
    if (m->type == MOB_BUNNY) { m->flee = (uint8_t)kind_flee(m->type, m->gene); m->vy = 0.25f; call(m, 0); return; }   /* a small one: too quick to strike */
    m->hp -= dmg;
    m->hurt = 8;
    if (m->type == MOB_BOAR || m->type == MOB_FOX) m->flee = (uint8_t)kind_flee(m->type, m->gene);
    if (m->type == MOB_FOX) m->pad1 = 0;
    call(m, 0);
    if (m->hp <= 0) { m->kx *= 1.6f; m->kz *= 1.6f; kill(m, true); }   /* the last blow sends it further */
}

void mob_shock(int i, int dmg, float dx, float dz)
{
    mob_t *m = &mobs[i];
    float a = (dx < 0 ? -dx : dx) + (dz < 0 ? -dz : dz), n = a > 0.1f ? 1.0f / a : 0.0f;   /* away from the strike */
    m->kx = dx * n * 0.4f; m->kz = dz * n * 0.4f; m->vy = 0.25f; m->hurt = 8;
    call(m, 0);
    if (m->pet) { m->kx = m->kz = 0; return; }              /* a pet is stunned, never killed (the bond is the game's) */
    m->hp -= dmg;
    if (m->hp <= 0) kill(m, false);
}

/* ---------- pets ---------- */

static bool likes(int type, int id)
{
    if (type == MOB_OWL) return id == I_SEEDS || id == I_WHEAT;
    if (type == MOB_BOAR) return id == I_APPLE || id == I_WHEAT;
    if (type == MOB_BUNNY) return id == I_SEEDS || (id >= FLOWER_R && id <= FLOWER_W);
    return false;
}

static void use_up_held(void)
{
    slot_t *s = &P.inv[P.sel];
    if (M.mode == MODE_CREATIVE) return;
    if (--s->n == 0) s->id = 0;
}

/* ---------- the bond ----------
 * Grows with time together (a point a minute following near you), a treat it loves (2), a photo it
 * asked for (4), each find it hands over (1); it never falls, and nothing is lost for being away.
 * No number is shown: each stage is something the pet now does, said once when it comes. Five
 * minutes together bring the first, the last an hour. The owl rides your shoulder, so it only
 * gets the glow. */

static const uint8_t bond_at[4] = {BOND_CLOSE, BOND_TRICK, BOND_GLOW, BOND_REST};

static bool walks(int type) { return type != MOB_OWL; }

void pet_bond(int p, int n)
{
    if (p < 0 || p >= MAX_PETS || !M.pets[p].type || n <= 0) return;
    pet_t *pt = &M.pets[p];
    int was = pt->bond, now = was + n > 255 ? 255 : was + n;
    pt->bond = (uint8_t)now;
    static const char *const said[4][2] = {
        {"%s STAYS CLOSER NOW", "IT KNOWS YOU WELL"}, {"%s LEARNED A TRICK!", "STAND STILL NEAR IT"},
        {"%s GLOWS IN THE DARK", "BRAVE BY YOUR SIDE AT NIGHT"}, {"%s HAS A FAVOURITE BLOCK", "IT RESTS BY WHAT YOU BUILD MOST"}};
    for (int s = 0; s < 4; s++) {
        if (was >= bond_at[s] || now < bond_at[s]) continue;
        trail(TK_BOND, p | s << 2);
        if (!walks(pt->type) && s != 2) continue;      /* nothing new to see on the owl but the glow */
        char nm[9], a[40];
        pet_name(pt, nm);
        ui_fmt(a, sizeof a, said[s][0], nm);
        toast(a, said[s][1]);
        sfx(SFX_LOVE);
        for (int i = 0; i < MAX_MOBS; i++)                     /* a stage is a moment: hearts, a hop, a boop */
            if (mobs[i].pet == p + 1) { mobs[i].love = 60; if (mobs[i].vy == 0) mobs[i].vy = 0.2f; sfx_at(SFX_BOOP, mobs[i].x, mobs[i].y + 0.5f, mobs[i].z); }
    }
}

/* What you build near a pet becomes its favourite: a vote with a short memory (Boyer-Moore's
   majority, sureness 0..3), so the block built most near it wins and one odd block does not. */
void pets_saw_place(int id)
{
    if (id <= AIR || id >= 64 || id == CROP0 || id == SAPLING) return;   /* (those grow into something else) */
    for (int i = 0; i < MAX_MOBS; i++) {
        const mob_t *m = &mobs[i];
        float dx = m->x - P.x, dz = m->z - P.z;
        if (!m->pet || m->dying || !walks(m->type) || dx * dx + dz * dz > 8.0f * 8.0f) continue;
        uint8_t *f = &M.fav[m->pet - 1];
        int fid = *f & 63, sure = *f >> 6;
        if (!sure) { fid = id; sure = 1; }
        else if (fid == id) { if (sure < 3) sure++; }
        else sure--;
        *f = (uint8_t)(fid | sure << 6);
    }
}

void mob_use(int i, int held)
{
    mob_t *m = &mobs[i];
    if (m->type == MOB_GLOOM) return;
    if (m->pet) {
        pet_t *pt = &M.pets[m->pet - 1];
        char nm[9];
        pet_name(pt, nm);
        m->love = 40;
        if (likes(m->type, held)) { use_up_held(); sfx(SFX_LOVE); toast_now(nm, "LOVES IT!"); pet_bond(m->pet - 1, 2); return; }
        pt->sit = !pt->sit;
        sfx(SFX_OK);
        toast_now(nm, pt->sit ? "WILL WAIT HERE" : "FOLLOWS YOU");
        return;
    }
    if (!likes(m->type, held)) {
        char a[24];
        ui_fmt(a, sizeof a, m->type == MOB_FOX ? "A %s TAKES NO FOOD" : "A %s LIKES", kind_called(m->type, gene_of(m), home_of(m)));
        toast(a, m->type == MOB_FOX ? "FROM A HAND" : m->type == MOB_BOAR ? "APPLES AND WHEAT" : "SEEDS AND FLOWERS");   /* answer */
        return;
    }
    use_up_held();
    m->love = 40; m->flee = 0;
    sfx(SFX_LOVE);
    if (++m->fed < 2) { toast("IT LIKES YOU!", "ONE MORE TREAT..."); return; }
    int p = 0, tame = 0;
    for (int i = 0; i < MAX_PETS; i++) tame += M.pets[i].type && M.pets[i].type != MOB_OWL;
    while (p < MAX_PETS && M.pets[p].type) p++;
    if (p == MAX_PETS || tame >= MAX_PETS - 1) { toast("YOU HAVE 3 PETS", "THAT IS A LOT OF LOVE!"); return; }   /* (a place kept for the owl) */
    pet_t *pt = &M.pets[p];
    memset(pt, 0, sizeof *pt);
    pt->type = m->type; pt->x = m->x; pt->y = m->y; pt->z = m->z;
    tally_tamed(m->type); trail(TK_TAME, m->type);
    const char *nm = words_at(WL_PET_IDEAS, (int)(hash4(ffloor(m->x), (int)M.frames, ffloor(m->z), 97) % (uint32_t)words_n(WL_PET_IDEAS)));
    for (int k = 0; k < 8 && nm[k]; k++) pt->name[k] = nm[k];
    m->pet = (uint8_t)(p + 1); m->hp = 10; m->hurt = 0; m->fed = 0; m->pad0 = m->pad1 = m->pad2 = m->pad4 = 0;
    M.fav[p] = 0;
    SES.tamed = (int8_t)p;
    album_find(AL_PLACE, PL_PET);
    names_open(E_PET_NAME, p);
}

/* A pet that comes as a gift (the giant tree's owl): placed where it was, named by the player next. */
int pet_adopt(int type, float x, float y, float z)
{
    int p = 0;
    while (p < MAX_PETS && M.pets[p].type) p++;
    if (p == MAX_PETS) return -1;
    pet_t *pt = &M.pets[p];
    memset(pt, 0, sizeof *pt);
    pt->type = (uint8_t)type; pt->x = x; pt->y = y; pt->z = z;
    M.fav[p] = 0;
    tally_tamed(type); trail(TK_TAME, type);
    const char *nm = words_at(WL_PET_IDEAS, (int)(hash4(ffloor(x), (int)M.frames, ffloor(z), 98) % (uint32_t)words_n(WL_PET_IDEAS)));
    for (int k = 0; k < 8 && nm[k]; k++) pt->name[k] = nm[k];
    SES.tamed = (int8_t)p;
    album_find(AL_MOB, type);
    album_find(AL_PLACE, PL_PET);
    return p;
}

/* A dry spot on solid ground close to the player, behind and to the sides so it is out of the way. */
static void pet_land(int p, int type, float *ox, float *oy, float *oz)
{
    mob_t t = {0};
    t.type = (uint8_t)type;
    for (int k = 0; k < 8; k++) {
        float a = P.yaw + PI_F + (float)((p - 1) * 0.9 + (k & 1 ? 1 : -1) * (k >> 1) * 0.6);
        t.x = P.x + fcos(a) * 2.5f; t.y = P.y; t.z = P.z + fsin(a) * 2.5f;
        if (mob_blocked(&t, t.x, t.y, t.z) || !mob_blocked(&t, t.x, t.y - 0.05f, t.z)) continue;
        if (get(ffloor(t.x), ffloor(t.y + 0.3f), ffloor(t.z)) == WATER) continue;
        *ox = t.x; *oy = t.y; *oz = t.z;
        return;
    }
    *ox = P.x; *oy = P.y; *oz = P.z;
}

/* Put following pets next to the player (after a respawn or a long trip). */
void pets_place_near_player(void)
{
    for (int p = 0; p < MAX_PETS; p++) {
        pet_t *pt = &M.pets[p];
        if (!pt->type || pt->sit) continue;
        pet_land(p, pt->type, &pt->x, &pt->y, &pt->z);
        for (int i = 0; i < MAX_MOBS; i++)
            if (mobs[i].type && mobs[i].pet == p + 1) { mobs[i].x = pt->x; mobs[i].y = pt->y; mobs[i].z = pt->z; mobs[i].vy = 0; mobs[i].stuck = 0; }
    }
}

/* A mob for each pet that is near, none for those that are far. */
static void pets_sync(void)
{
    for (int p = 0; p < MAX_PETS; p++) {
        pet_t *pt = &M.pets[p];
        if (!pt->type) continue;
        int k = -1;
        for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type && mobs[i].pet == p + 1) k = i;
        float dx = pt->x - P.x, dz = pt->z - P.z;
        if (!pt->sit && dx * dx + dz * dz > 14.0f * 14.0f) {     /* left behind: catch up */
            pets_place_near_player();
            dx = pt->x - P.x; dz = pt->z - P.z;
        }
        bool near = in_window(ffloor(pt->x), ffloor(pt->z)) && dx * dx + dz * dz < 20.0f * 20.0f;
        if (k >= 0 && !near) { mobs[k].type = 0; continue; }
        if (k >= 0 || !near) continue;
        k = mob_slot(MN_PET);                                    /* a free slot, or a grazer's: it walks off first */
        if (k < 0) continue;
        mob_t *m = &mobs[k];
        memset(m, 0, sizeof *m);
        m->type = pt->type; m->pet = (uint8_t)(p + 1); m->hp = 10;
        m->x = pt->x; m->y = pt->y; m->z = pt->z;
    }
}

void pets_show(void) { pets_sync(); }

/* The owl: flies after you to just over your right shoulder (no ground needed), rises over what is in
   its way, comes straight to you when it falls far behind; perches when it waits (then it walks and
   falls like the others). At night or under ground it hoots when a Gloom comes within 12 blocks. */
static bool owl_fly(mob_t *m, uint32_t frame)
{
    pet_t *pt = &M.pets[m->pet - 1];
    if (pt->sit) return false;
    float tx = P.x - fsin(P.yaw) * 0.8f, tz = P.z + fcos(P.yaw) * 0.8f, ty = P.y + 1.75f;
    float dx = tx - m->x, dy = ty - m->y, dz = tz - m->z, d2 = dx * dx + dy * dy + dz * dz;
    float sp = d2 > 64 ? 0.24f : d2 > 4 ? 0.13f : d2 > 0.05f ? 0.05f : 0;
    if (sp > 0) {
        float inv = isqrt_f(d2);
        float nx = m->x + dx * inv * sp, ny = m->y + dy * inv * sp, nz = m->z + dz * inv * sp;
        if (!mob_blocked(m, nx, ny, nz)) { m->x = nx; m->y = ny; m->z = nz; m->stuck = 0; }
        else if (!mob_blocked(m, m->x, m->y + 0.15f, m->z)) { m->y += 0.15f; m->stuck++; }   /* up and over */
        else m->stuck++;
        m->mx = dx; m->mz = dz;
    } else { m->mx = fcos(P.yaw); m->mz = fsin(P.yaw); }   /* on your shoulder: looks where you look */
    if (m->stuck > 60 || d2 > 24.0f * 24.0f) {             /* lost: it finds you */
        m->x = tx; m->y = ty; m->z = tz; m->stuck = 0;
        if (mob_blocked(m, m->x, m->y, m->z)) { m->x = P.x; m->y = P.y + 1.0f; m->z = P.z; }
    }
    m->vy = 0; m->kx = m->kz = 0;
    static uint32_t hoot_at;
    static int hoots;
    int px = ffloor(P.x), py = ffloor(P.y + 1.0f), pz = ffloor(P.z);
    if (frame - hoot_at > 15u * TARGET_FPS && (sky_S <= 3 || sky_at(px, py, pz) > 2))
        for (int i = 0; i < MAX_MOBS; i++) {
            const mob_t *g = &mobs[i];
            float gx = g->x - P.x, gy = g->y - P.y, gz = g->z - P.z;
            if (g->type != MOB_GLOOM || g->dying || gx * gx + gz * gz > 12.0f * 12.0f || gy * gy > 36.0f) continue;
            sfx_at(SFX_HOOT, g->x, g->y + 1.0f, g->z);
            m->love = 20;
            hoot_at = frame;
            if (hoots++ < 3) { char nm[9]; pet_name(pt, nm); toast_now("HOOT! A GLOOM IS NEAR", nm); }
            break;
        }
    pt->x = m->x; pt->y = m->y; pt->z = m->z;
    return true;
}

/* ---------- the update ---------- */

/* You standing still: a close pet's trick (every 7 s after 4), a closer one's rest by its favourite
   block (after 8), on the ground beside the nearest one within 6 blocks of you. */
static uint32_t still;                                     /* frames you have not moved */
static uint8_t  tricked;                                   /* pets whose trick the trail has this time still */
static uint8_t  trick_t[MAX_PETS], rest[MAX_PETS];        /* rest: 1 a spot, 2 none near */
static uint16_t rest_t[MAX_PETS];                          /* frames walking to it */
static int16_t  rest_x[MAX_PETS], rest_y[MAX_PETS], rest_z[MAX_PETS];

static bool rest_find(int p)
{
    if (M.fav[p] >> 6 < 2) return false;                  /* not sure yet */
    int id = M.fav[p] & 63, px = ffloor(P.x), py = ffloor(P.y), pz = ffloor(P.z), best = 1 << 30;
    static const int8_t n4[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int y = py - 2; y <= py + 2; y++)
        for (int z = pz - 6; z <= pz + 6; z++)
            for (int x = px - 6; x <= px + 6; x++) {
                if (get(x, y, z) != id) continue;
                for (int k = 0; k < 4; k++)
                    for (int fy = y - 1; fy <= y + 1; fy++) {
                        int nx = x + n4[k][0], nz = z + n4[k][1], d = (nx - px) * (nx - px) + (nz - pz) * (nz - pz) + (fy - py) * (fy - py);
                        if (d >= best || d < 2 || get(nx, fy, nz) != AIR || get(nx, fy + 1, nz) != AIR || !(bflag[get(nx, fy - 1, nz)] & F_SOLID)) continue;
                        best = d; rest_x[p] = (int16_t)nx; rest_y[p] = (int16_t)fy; rest_z[p] = (int16_t)nz;
                    }
            }
    if (best == 1 << 30) { rest[p] = 2; return false; }  /* none near: not looked for again until you move */
    rest[p] = 1; rest_t[p] = 0;
    return true;
}

/* A Gloom's way round. It walks straight at you; when it has got no nearer for a while it steps aside (a wall's
   corner, a tree), and when that does not help either it searches a way: A* over the columns round it (weighted
   twice towards you, as Minecraft's is), at most PF_NODES nodes in a PF_W x PF_W window. A search is spread over
   frames, PF_SLICE nodes a frame, one at a time; a Gloom that finds none rests PF_REST frames. The path is PF_STEPS
   cells at most; reaching its end, the chase goes on and a longer way is searched if it is stuck again.
   Raiders have their own trail (siege.c). */
#define PF_R     12
#define PF_W     (2 * PF_R + 1)
#define PF_NODES 250
#define PF_STEPS 24
#define PF_SLICE 6
#define PF_REST  180
typedef struct { int8_t x, y, z; uint8_t parent, g; bool done; } pf_node_t;
typedef struct { int sx, sz; int8_t x[PF_STEPS], z[PF_STEPS]; uint8_t n, i, t; } pf_path_t;
static pf_node_t pf_n[PF_NODES];
static uint8_t   pf_at[PF_W * PF_W];                           /* a column's node + 1, 0 not reached */
static pf_path_t pf_path[MAX_MOBS];
static struct { int owner, n, best, bh, it, tx, tz, sx, sy, sz; uint32_t frame; } pf = {.owner = -1};

static int pf_abs(int a) { return a < 0 ? -a : a; }

static bool pf_stand(const mob_t *m, int x, int y, int z)
{
    float cx = (float)x + 0.5f, cz = (float)z + 0.5f;
    return !mob_blocked(m, cx, (float)y, cz) && mob_blocked(m, cx, (float)y - 0.05f, cz);
}

static bool pf_busy(uint32_t frame) { return pf.owner >= 0 && frame - pf.frame <= 2; }   /* an owner that went away is let go */

static void pf_begin(const mob_t *m, int i, uint32_t frame, int gx, int gz)
{
    pf.owner = i; pf.frame = frame; pf.it = 0;
    pf.sx = ffloor(m->x); pf.sy = ffloor(m->y + 0.01f); pf.sz = ffloor(m->z);
    int tx = gx - pf.sx, tz = gz - pf.sz;                       /* a goal out of the window: the nearest edge of it */
    pf.tx = tx < -PF_R ? -PF_R : tx > PF_R ? PF_R : tx; pf.tz = tz < -PF_R ? -PF_R : tz > PF_R ? PF_R : tz;
    memset(pf_at, 0, sizeof pf_at);
    pf_n[0] = (pf_node_t){0, 0, 0, 0, 0, false};
    pf_at[PF_R * PF_W + PF_R] = 1;
    pf.n = 1; pf.best = 0; pf.bh = 1 << 20;
}

/* PF_SLICE more nodes: 0 still searching, 1 a path is in out, 2 none (no node nearer to you than where it stands) */
static int pf_run(const mob_t *m, uint32_t frame, pf_path_t *out)
{
    static const int8_t dir[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    pf.frame = frame;
    bool end = false;
    for (int s = 0; s < PF_SLICE && !end; s++) {
        int c = -1, cf = 1 << 20;
        for (int k = 0; k < pf.n; k++) {
            if (pf_n[k].done) continue;
            int f = pf_n[k].g + 2 * (pf_abs(pf_n[k].x - pf.tx) + pf_abs(pf_n[k].z - pf.tz));
            if (f < cf) { cf = f; c = k; }
        }
        if (c < 0 || ++pf.it > PF_NODES) { end = true; break; }
        pf_n[c].done = true;
        int h = pf_abs(pf_n[c].x - pf.tx) + pf_abs(pf_n[c].z - pf.tz);
        if (h < pf.bh) { pf.bh = h; pf.best = c; }
        if (h <= 1) { end = true; break; }                      /* next to you */
        for (int d = 0; d < 4 && pf.n < PF_NODES; d++) {
            int nx = pf_n[c].x + dir[d][0], nz = pf_n[c].z + dir[d][1];
            if (nx < -PF_R || nx > PF_R || nz < -PF_R || nz > PF_R || pf_at[(nz + PF_R) * PF_W + nx + PF_R]) continue;
            for (int dy = 1; dy >= -2; dy--) {                  /* up a block, level, down one or two */
                int ny = pf_n[c].y + dy;
                if (!pf_stand(m, pf.sx + nx, pf.sy + ny, pf.sz + nz)) continue;
                if (dy > 0 && mob_blocked(m, (float)(pf.sx + pf_n[c].x) + 0.5f, (float)(pf.sy + pf_n[c].y + 1), (float)(pf.sz + pf_n[c].z) + 0.5f)) continue;
                if (dy < 0 && mob_blocked(m, (float)(pf.sx + nx) + 0.5f, (float)(pf.sy + pf_n[c].y), (float)(pf.sz + nz) + 0.5f)) continue;
                pf_n[pf.n] = (pf_node_t){(int8_t)nx, (int8_t)ny, (int8_t)nz, (uint8_t)c, (uint8_t)(pf_n[c].g + 1), false};
                pf_at[(nz + PF_R) * PF_W + nx + PF_R] = (uint8_t)(pf.n + 1);
                pf.n++;
                break;
            }
        }
    }
    if (!end) return 0;
    if (pf.best == 0) return 2;
    uint8_t rev[PF_NODES];
    int len = 0;
    for (int k = pf.best; k != 0; k = pf_n[k].parent) rev[len++] = (uint8_t)k;
    out->sx = pf.sx; out->sz = pf.sz; out->i = 0; out->t = 0;
    out->n = (uint8_t)(len < PF_STEPS ? len : PF_STEPS);
    for (int j = 0; j < out->n; j++) { out->x[j] = pf_n[rev[len - 1 - j]].x; out->z[j] = pf_n[rev[len - 1 - j]].z; }
    return 1;
}

/* Bends the walk of Gloom i (not a raider) that is chasing: aside, or along a searched path. d2: its distance to you. */
static void gloom_steer(mob_t *m, int i, uint32_t frame, float d2, float *wx, float *wz)
{
    pf_path_t *p = &pf_path[i];
    if (m->think > 0) m->think--;
    if (p->n) {                                                 /* along a path */
        float ex = (float)(p->sx + p->x[p->i]) + 0.5f - m->x, ez = (float)(p->sz + p->z[p->i]) + 0.5f - m->z, e2 = ex * ex + ez * ez;
        if (e2 > (float)(PF_R + 3) * (float)(PF_R + 3) || ++p->t > 90) { p->n = 0; m->think = PF_REST; }   /* lost it, or the way is shut */
        else {
            if (e2 < 0.12f) { p->t = 0; if (++p->i >= p->n) p->n = 0; }
            if (p->n) { float inv = isqrt_f(e2 + 0.001f); *wx = ex * inv; *wz = ez * inv; return; }
        }
        m->best = 0; m->stuck = 0;
        return;
    }
    if (d2 < 1.21f) { m->best = 0; m->stuck = 0; return; }      /* in reach of a blow: it fights, it is not stuck (at 2 blocks a bush between can hold it) */
    if (m->best <= 0 || d2 < m->best - 1.0f || d2 > m->best + 4.0f) { m->best = d2; m->stuck = 0; return; }
    m->stuck++;
    if (pf.owner == i && pf_busy(frame)) {                      /* its search goes on, a slice a frame */
        int r = pf_run(m, frame, p);
        if (r) { pf.owner = -1; trail(TK_STUCK, r == 1 ? 4 : 5); if (r == 2) m->think = PF_REST; }
    } else if (m->stuck >= 90 && !m->think && !pf_busy(frame)) pf_begin(m, i, frame, ffloor(P.x), ffloor(P.z));
    if (m->pad1 & 63) {                                         /* aside, for a few frames */
        float px = -*wz, pz = *wx, s = m->pad1 & 128 ? -1.0f : 1.0f;
        if (mob_blocked(m, m->x + px * s * 0.6f, m->y, m->z + pz * s * 0.6f)) m->pad1 ^= 128;   /* shut that side: the other */
        s = m->pad1 & 128 ? -1.0f : 1.0f;
        *wx = px * s; *wz = pz * s;
        m->pad1--;
        return;
    }
    if (m->stuck >= 30 && m->stuck % 30 == 0) {                 /* the first time, and again if it did not help */
        if (m->stuck == 30) trail(TK_STUCK, 3);
        m->pad1 = (uint8_t)((i & 1 ? 128 : 0) | 40);
    }
}

/* a wild one in heavy rain goes under cover (a tree's leaves, a roof), as animals do: stays if covered, else walks
   to the nearest covered ground within 6 blocks; false: none near, it wanders on */
static bool shelter(mob_t *m)
{
    int x0 = ffloor(m->x), y0 = ffloor(m->y), z0 = ffloor(m->z);
    if (sky_at(x0, y0, z0) > 0) {
        m->mx = m->mz = 0;
        if (m->best == 0) { m->best = 1; trail(TK_WILD, WA_SHELTER | m->type << 3); }
        return true;
    }
    for (int r = 1; r <= 6; r++)
        for (int d = 0; d < 8; d++) {
            static const int8_t way[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, -1}, {1, -1}, {-1, 1}};
            int dx = way[d][0], dz = way[d][1];
            int x = x0 + dx * r, z = z0 + dz * r;
            for (int y = y0 - 1; y <= y0 + 1; y++)
                if (standable(x, y, z) && sky_at(x, y, z) > 0) {
                    float inv = isqrt_f((float)(dx * dx + dz * dz));
                    m->mx = (float)dx * inv; m->mz = (float)dz * inv;
                    return true;
                }
        }
    return false;
}

/* Wary of you (ALIVE.md step 4): a wild grazer looks up at you from WARY_K times its flight distance and runs from it,
   the distance as real animals' (Stankowich 2008): longer as you come faster, shorter as you creep or stand, half on a
   town's land (used to people); never from one holding its food, or one you have begun to feed. One that runs starts
   the others near it and the birds; a bird's flight makes the grazers near it look up, its scold at a fox makes them
   run from the fox sooner (mammals heed birds' alarms: Magrath 2015). pad2: frames left looking | WARY_CALLED. */
static void react(int cause, int type) { trail(TK_SMALL, 3 | cause << 2 | (type == MOB_BOAR) << 5); }

static void bolt(mob_t *m, int cause)
{
    m->flee = (uint8_t)kind_flee(m->type, m->gene); m->pad2 = 0;
    if (m->type == MOB_BOAR) call(m, 3);                       /* a boar's snort; a rabbit runs silent */
    react(cause, m->type);
    for (int j = 0; j < MAX_MOBS; j++) {                       /* the others near it run too */
        mob_t *o = &mobs[j];
        float ex = o->x - m->x, ez = o->z - m->z;
        if (o == m || (o->type != MOB_BUNNY && o->type != MOB_BOAR) || o->pet || o->dying || o->flee || o->fed || ex * ex + ez * ez > WARY_SPREAD * WARY_SPREAD) continue;
        o->flee = (uint8_t)kind_flee(o->type, o->gene); o->pad2 = 0;
        react(RC_SPREAD, o->type);
    }
    small_scare(m->x, m->z);
}

void mobs_heed(float x, float z, float r, bool called)    /* a bird flew up here (called: scolding a hunter) */
{
    for (int j = 0; j < MAX_MOBS; j++) {
        mob_t *o = &mobs[j];
        float ex = o->x - x, ez = o->z - z;
        if ((o->type != MOB_BUNNY && o->type != MOB_BOAR) || o->pet || o->dying || o->flee || ex * ex + ez * ez > r * r) continue;
        if (!(o->pad2 & 127)) react(called ? RC_CALL : RC_BIRDS, o->type);
        o->pad2 = (uint8_t)(called ? WARY_CALLED | 127 : WARY_LOOK | (o->pad2 & WARY_CALLED));
    }
}

bool mobs_hunter_near(float x, float z, float r)           /* a wild fox within r */
{
    for (int j = 0; j < MAX_MOBS; j++) {
        const mob_t *o = &mobs[j];
        float ex = o->x - x, ez = o->z - z;
        if (o->type == MOB_FOX && !o->pet && !o->dying && ex * ex + ez * ez < r * r) return true;
    }
    return false;
}

static void wary(mob_t *m, uint32_t frame, float dx, float dz, float d2, float pace, float *sp)
{
    if (!(m->pad2 & 127)) m->pad2 = 0;
    else if (!(m->pad2 & WARY_CALLED) || frame % 4 == 0) m->pad2--;   /* after a scold it stays watchful four times as long */
    int held = P.inv[P.sel].n ? P.inv[P.sel].id : 0;
    if (m->flee || m->fed || likes(m->type, held) || P.hp <= 0) return;
    float fid = kind_wary(m->gene) * (0.5f + 0.5f * pace) * (keep_land_at(ffloor(m->x), ffloor(m->z)) ? 0.5f : 1.0f);
    if (d2 < fid * fid) { bolt(m, RC_YOU); return; }
    if (d2 < WARY_K * WARY_K * fid * fid) {
        if (!(m->pad0 & 2)) { m->pad0 |= 2; react(RC_LOOK, m->type); }   /* (on the trail once a creature) */
        if ((m->pad2 & 127) < WARY_LOOK) m->pad2 = (uint8_t)(WARY_LOOK | (m->pad2 & WARY_CALLED));
    }
    if (m->pad2 & 127) { *sp = 0; m->mx = dx; m->mz = dz; }   /* head up, facing you, still */
}

/* A hunter that could take you (LIFE.md 12, life.h): its window tonight, widened by its pack, its hunger and the moon's hungry week, holds your
   70 kg, and its boldness (eco_bold) plus its hunger reaches LIFE_ATTACK_BOLD; a small or timid one is an ordinary fox and keeps off. */
#define HARM_MIN_KG  25.0f                 /* under this no pack, however hungry, reaches 70 kg (life_takes): not asked */
#define HARM_SEE     22.0f                 /* blocks: it watches from here */
#define HARM_RING    9.0f                  /* and follows at this distance, until it has followed long enough */
#define HARM_FOLLOW  60                    /* pad2's count (a step each 2 frames) when it has followed you: a growl */
#define HARM_CLOSE   127                   /* and when it closes in */
static bool hunter_harm(const mob_t *m)
{
    float kg = kind_kg(m->gene);
    if (kg < HARM_MIN_KG) return false;
    int cx = ffloor(m->x), cz = ffloor(m->z), ph = moon_phase();
    bool spring = (m->pad0 & 8) && season_at(cx, cz, -1) == SPRING;
    float hu = life_hunger(spring, eco_count(cx, cz, EK_GRAZER), ph);
    return life_takes(kg, LIFE_PLAYER_KG, life_pack(eco_count(cx, cz, EK_HUNTER)), hu) && life_drive(eco_bold(cx, cz), hu);
}

static bool hunter_mind(mob_t *m, uint32_t frame, float dx, float dz, float d2, float *wx, float *wz, float *sp)
{
    if (d2 > HARM_SEE * HARM_SEE || m->flee || P.hp <= 0 || M.mode == MODE_CREATIVE || S.nights == NIGHTS_NONE || (m->pad0 & 4)) return false;
    if (kind_kg(m->gene) < HARM_MIN_KG || !hunter_harm(m)) return false;
    bool woken = m->pad0 & 32;                                  /* (woken in its den: provoked, no hour and no moon asked) */
    int ph = moon_phase(), n = m->pad2 & 127;
    float inv = isqrt_f(d2 + 0.001f), dark_h = life_dark_hours(ph);
    int pack = life_pack(eco_count(ffloor(m->x), ffloor(m->z), EK_HUNTER));
    if (!woken) {
        if (!mood.night) { m->pad2 = 0; return false; }
        int L = LK_DAY_LEN, ns = night_start(), hs = (int)M.tod >= ns ? (int)M.tod - ns : (int)M.tod + L - ns, hr = (int)M.tod / (L / 24) + 1;
        if (m->best != (float)hr) {                              /* each game hour it decides again whether it comes */
            m->best = (float)hr;
            if (life_comes(ph, (float)hs * 24.0f / (float)L, (int)(hash4((int)M.day, hr, ffloor(m->x), ffloor(m->z)) & 255))) m->pad0 |= 128;
            else m->pad0 &= (uint8_t)~128;
        }
        if (!(m->pad0 & 128)) { m->pad2 = 0; return false; }
    }
    int arg = (int)(dark_h > 0) << 3 | (pack - 1) << 4;
    bool lit = mood.night && light_at(ffloor(P.x), ffloor(P.y + 0.5f), ffloor(P.z)) >= LIFE_LIGHT_OFF;
    if (lit) {                                                   /* your light drives it back: it goes off and does not come again this hour */
        m->pad2 = 0; trail(TK_HARM, 3 | arg);
        m->flee = 90; m->pad0 &= (uint8_t)~(128 | 32);
        return false;
    }
    for (int j = 0; j < MAX_MOBS; j++)
        if (mobs[j].type == MOB_GLOOM && !mobs[j].pet && !mobs[j].dying && (mobs[j].x - P.x) * (mobs[j].x - P.x) + (mobs[j].z - P.z) * (mobs[j].z - P.z) < 12.0f * 12.0f) {
            if (n == 0 || (frame & 63) == 0) trail(TK_HARM, 4 | arg);                  /* a Gloom has you: it waits, and watches */
            *wx = dx * inv; *wz = dz * inv; *sp = 0; m->mx = dx; m->mz = dz;
            return true;
        }
    if (n == 0) { trail(TK_HARM, 0 | arg); if (!woken) call(m, 0); }
    if (n < HARM_CLOSE && !woken) {
        if (frame % 2 == 0) { n++; m->pad2 = (uint8_t)n; }
        if (n == HARM_FOLLOW) { sfx_at(SFX_GROWL, m->x, m->y + 1.0f, m->z); trail(TK_HARM, 1 | arg); }
        if (d2 > HARM_RING * HARM_RING) { *wx = dx * inv; *wz = dz * inv; *sp = 0.06f; }   /* follows at a distance */
        else { *wx = dx * inv; *wz = dz * inv; *sp = 0; }                                    /* and watches */
        return true;
    }
    *wx = dx * inv; *wz = dz * inv; *sp = d2 > 0.8f ? 0.09f : 0;
    if (d2 < 1.1f && !m->cd && P.y + 1.0f > m->y && P.y < m->y + 1.6f) {
        player_hurt(S.nights == NIGHTS_GENTLE ? 1 : 3, dx * inv, dz * inv, HC_OTHER);
        trail(TK_HARM, 2 | arg);
        m->cd = 30;
    }
    return true;
}

/* The fox: shy of you (it keeps FOX_SHY blocks off, and runs when hurt), it stalks the nearest grazer it can take (a
   bunny, a boar no bigger than itself by much, or a young or old one: predators take the weak), slowly while far,
   then a dash; a dash that has not caught it in FOX_DASH_T gives up and rests. A catch is the cell's own predation
   (eco.c) shown, not more of it: the count already has it. Fed, it rests a minute. */
static void fox_mind(mob_t *m, int i, uint32_t frame, float dx, float dz, float d2, bool wet, float *wx, float *wz, float *sp)
{
    if (m->pad0 & 8) {                                         /* a den's hunter (dens.c) */
        bool harm = hunter_harm(m), walk = P.vx * P.vx + P.vz * P.vz >= 0.08f * 0.08f;
        if (m->pad0 & 4) {                                     /* asleep: it wakes as you come near (a walk 2.5 blocks, a creep 1.2) */
            if (d2 > (walk ? 6.25f : 1.44f) || P.hp <= 0) { *sp = 0; *wx = *wz = 0; return; }
            m->pad0 = (uint8_t)((m->pad0 & ~4) | 32);                  /* (woken: if it can take you and is bold enough it will not let you off) */
            sfx_at(SFX_GROWL, m->x, m->y + 1.0f, m->z);
            m->flee = harm ? 0 : 60;                           /* one that cannot take you, or is too timid to, runs */
        }
        if (!(m->pad0 & 16)) { m->pad0 |= 16; trail(TK_CAVE, 1 | (season_at(ffloor(m->x), ffloor(m->z), -1) == WINTER ? DS_ASLEEP : DS_OUT) << 2 | harm << 4 | (m->gene >> 5) << 5); }
    }
    if (hunter_mind(m, frame, dx, dz, d2, wx, wz, sp)) return;
    if (m->flee || (d2 < FOX_SHY * FOX_SHY && P.hp > 0)) {    /* away from you */
        if (m->flee) m->flee--;
        float inv = isqrt_f(d2 + 0.001f);
        *wx = -dx * inv; *wz = -dz * inv; *sp = 0.10f * kind_speed(MOB_FOX, m->gene); m->pad1 = 0; m->stuck = 0;
        return;
    }
    if (m->fed) { if (frame % 16 == 0) m->fed--; }
    else {
        const mob_t *pr = m->pad1 ? &mobs[m->pad1 - 1] : NULL;
        if (!pr || (pr->type != MOB_BUNNY && pr->type != MOB_BOAR) || pr->pet || pr->dying) {   /* look for one */
            float best = FOX_SEE * FOX_SEE;
            pr = NULL; m->pad1 = 0;
            for (int j = 0; j < MAX_MOBS; j++) {
                const mob_t *o = &mobs[j];
                if ((o->type != MOB_BUNNY && o->type != MOB_BOAR) || o->pet || o->dying) continue;
                if (!kind_takes(m->gene, o->gene, mob_young(o) || mob_old(o))) continue;   /* too big to take */
                float ex = o->x - m->x, ez = o->z - m->z, e2 = ex * ex + ez * ez;
                if (e2 < best) { best = e2; pr = o; m->pad1 = (uint8_t)(j + 1); }
            }
        }
        if (pr) {
            float ex = pr->x - m->x, ez = pr->z - m->z, e2 = ex * ex + ez * ez, inv = isqrt_f(e2 + 0.001f);
            *wx = ex * inv; *wz = ez * inv;
            bool boar = pr->type == MOB_BOAR, cat = plan_of(m) == KP_STALKER;   /* a stalker creeps closer, then a short, fast rush */
            if (e2 > (cat ? CAT_DASH * CAT_DASH : FOX_DASH * FOX_DASH)) { *sp = cat ? 0.025f : 0.035f; m->stuck = 0; return; }   /* the stalk: slow and low */
            *sp = (cat ? 0.13f : 0.12f) * kind_speed(MOB_FOX, m->gene);   /* the rush: as fast as its mass runs */
            if (e2 < 0.6f * 0.6f) {                            /* caught */
                signs_kill(pr->x, pr->z, boar);            /* its fur stays there (signs.c) */
                kill(&mobs[m->pad1 - 1], false);
                m->fed = 120; m->pad1 = 0; m->stuck = 0;
                trail(TK_WILD, WA_HUNT | (1 | boar << 1) << 3);
            } else if (++m->stuck > (cat ? CAT_DASH_T : FOX_DASH_T)) {   /* it got away: a rest */
                m->fed = 20; m->pad1 = 0; m->stuck = 0;
                trail(TK_WILD, WA_HUNT | (boar << 1) << 3);
            }
            return;
        }
    }
    if (m->think-- <= 0) {                                     /* about its ground, a fox's trot */
        uint32_t r = hash4((int)frame, i, 4, 95);
        m->think = 40 + (int)(r % 80);
        float a = (float)(r >> 8 & 1023) * (2 * PI_F / 1024);
        bool walk = wet || (!m->fed && (r >> 20) % 3 > 0);
        m->mx = walk ? fcos(a) : 0; m->mz = walk ? fsin(a) : 0;
        if (mood.night && (r >> 24) % (season_now() == WINTER ? FOX_BARK / 3 : FOX_BARK) == 0) call(m, 0);   /* a bark in the dark, most in winter (their mating) */
    }
    *wx = m->mx; *wz = m->mz; *sp = 0.04f;
}

void mobs_update(uint32_t frame)
{
    director_tick();
    vault_tick(frame);
    siege_tick(frame);
    ruin_tick(frame);
    marches_tick(frame);
    eco_tick();
    if (frame % 40 == 0) spawn(frame);
    if (frame % (60u * TARGET_FPS) == 30) wild_year(frame);
    pets_sync();
    static float lx, lz;                                       /* you, standing still: a pet's trick, a rest */
    float mv2 = (P.x - lx) * (P.x - lx) + (P.z - lz) * (P.z - lz), pace = mv2 * isqrt_f(mv2 + 1e-12f) * (1.0f / 0.143f);   /* your pace, 1 a walk */
    if (pace > 1.6f) pace = 1.6f;
    if ((P.x - lx) * (P.x - lx) + (P.z - lz) * (P.z - lz) > 1e-4f || P.hp <= 0) { still = 0; tricked = 0; } else still++;
    lx = P.x; lz = P.z;
    bool dark = sky_S <= 3 || sky_at(ffloor(P.x), ffloor(P.y + 1.0f), ffloor(P.z)) > 2;   /* night, or under ground */
    int rain = climate_wet();
    if (mood.night && rain >= SHELTER_RAIN && !rain_night && S.nights != NIGHTS_NONE) trail(TK_WILD, WA_DARK);
    rain_night = mood.night && rain >= SHELTER_RAIN;
    int ml = mood.night ? moon_light() : 0;
    if (ml && ml != moon_night && S.nights != NIGHTS_NONE) trail(TK_WILD, WA_MOON | (ml > 0) << 3);
    moon_night = (int8_t)ml;
    if (frame % (60u * TARGET_FPS) == 0)                       /* a minute together */
        for (int i = 0; i < MAX_MOBS; i++) {
            const mob_t *m = &mobs[i];
            float dx = m->x - P.x, dz = m->z - P.z;
            if (m->pet && !m->dying && !M.pets[m->pet - 1].sit && dx * dx + dz * dz < 8.0f * 8.0f) pet_bond(m->pet - 1, 1);
        }
    for (int i = 0; i < MAX_MOBS; i++) {
        mob_t *m = &mobs[i];
        if (!m->type) continue;
        float dx = P.x - m->x, dz = P.z - m->z, d2 = dx * dx + dz * dz;
        if (m->pad3 && !in_window(ffloor(m->x), ffloor(m->z))) { siege_lost(m); m->type = 0; continue; }   /* a raider: only the window's edge */
        if (!m->pet && !m->pad3 && (d2 > 26.0f * 26.0f || !in_window(ffloor(m->x), ffloor(m->z)))) { m->type = 0; continue; }
        if ((m->pad0 & 64) && !m->dying && mob_grazer(m) && mob_unseen(m)) { m->type = 0; continue; }   /* sent to cover (mob_slot): out of your sight now, its slot goes to the need */
        if (m->dying && --m->dying == 0) { m->type = 0; continue; }
        if (m->dying && m->dying <= PUFF_T) continue;          /* smoke now: it hangs where the body was */
        if (m->hurt) m->hurt--;
        if (m->cd) m->cd--;
        if (m->love) m->love--;
        if (m->pet && m->type == MOB_OWL && !m->dying && owl_fly(m, frame)) continue;
        bool ground = mob_blocked(m, m->x, m->y - 0.05f, m->z);
        bool wet = get(ffloor(m->x), ffloor(m->y + 0.3f), ffloor(m->z)) == WATER;
        bool afloat = wet || get(ffloor(m->x), ffloor(m->y - 0.4f), ffloor(m->z)) == WATER;   /* bobbing on the surface counts */
        if (m->pet) {                                          /* wet fur: a shake to dry off when it leaves the water */
            if (afloat) { m->wett = 120; m->shake = 0; if (m->pad0 < 255) m->pad0++; }   /* pad0: frames spent soaking */
            else {
                if (m->wett == 120) { m->pad1 = m->pad0 >= 45; m->pad0 = 0; }   /* a paddle is not a swim: owes a shake only after a real one */
                if (m->wett) m->wett--;
                if (m->shake) { m->shake--; m->wett = m->wett > 3 ? m->wett - 3 : 0; }
            }
        }
        float seen = m->type == MOB_FOX ? 10.0f * 10.0f : 16.0f;   /* a fox is seen, never near */
        if (!m->pet && m->type != MOB_GLOOM && d2 < seen && frame % 15 == 0) album_find(AL_MOB, m->type);
        if (!m->pet && kind_drawn(m->type) && d2 < seen && !(m->pad0 & 1)) { m->pad0 |= 1; trail(TK_WILD, WA_MET | (m->gene >> 6 | plan_of(m) << 2) << 3); }   /* pad0: 1 met, 2 looked up at you (wary) */

        /* where to walk */
        float sp = 0, wx = 0, wz = 0;
        if (m->dying) {
            /* no mind left: only the blow and the fall below move it */
        } else if (m->type == MOB_GLOOM && m->pad3) {             /* a raider: its trail, its mouth, the store (siege.c) */
            int w = siege_raider(m, &wx, &wz, &sp);
            if (w == DKW_GONE) { m->type = 0; continue; }
            if (w == DKW_DIE) { kill(m, false); continue; }
            if (d2 < 1.1f && P.hp > 0 && !m->cd && P.y + 1.0f > m->y && P.y < m->y + 1.6f
                && !box_blocked(P.x, m->y, m->z, 0.05f, 1.6f) && !box_blocked(m->x, m->y, P.z, 0.05f, 1.6f)) {   /* in its way: it hits */
                float inv = isqrt_f(d2 + 0.001f);
                player_hurt(S.nights == NIGHTS_GENTLE ? 1 : 3, dx * inv, dz * inv, HC_GLOOM);
                m->cd = 30;
            }
            if (sp > 0 && m->stuck++ > 60) {                 /* caught on a tree or a cliff: a block on along its way, over what is there */
                m->stuck = 0;
                int up = 1;
                while (up <= 4 && box_blocked(m->x + wx, m->y + (float)up, m->z + wz, 0.3f, 1.8f)) up++;
                trail(TK_STUCK, up <= 4 ? 0 : (m->pad3 >> 4 & 3) == DKP_GO ? 2 : 1);
                if (up <= 4) { m->x += wx; m->z += wz; m->y += (float)up; }
                else if ((m->pad3 >> 4 & 3) == DKP_GO) { m->type = 0; continue; }   /* walled in on its way home: it is gone */
                else { m->x += wx; m->z += wz; m->y = (float)colh_at(ffloor(m->x), ffloor(m->z)); }
            }
        } else if (m->type == MOB_GLOOM) {
            if (d2 < 16.0f * 16.0f && M.mode != MODE_CREATIVE && P.hp > 0) {   /* creative: they walk the night as ever, but let you be */
                float inv = isqrt_f(d2 + 0.001f);
                wx = dx * inv; wz = dz * inv; sp = d2 > 0.8f ? 0.07f : 0;
                if (d2 < 1.1f && P.y + 1.0f > m->y && P.y < m->y + 1.6f && !m->cd
                    && ray_free(m->x, m->y + 1.0f, m->z, wx, 0, wz, 1.2f) >= 1.0f / isqrt_f(d2 + 0.001f) - 0.2f
                    && !box_blocked(P.x, m->y, m->z, 0.05f, 1.6f) && !box_blocked(m->x, m->y, P.z, 0.05f, 1.6f)) {   /* not through a wall, nor across a corner */
                    player_hurt(S.nights == NIGHTS_GENTLE ? 1 : 3, wx, wz, HC_GLOOM);
                    m->cd = 30;
                }
                /* heard before it is seen: a growl as it takes the trail, then every 2-4 s on it */
                if (!m->pad0 || hash4((int)frame, i, 0, 94) % 90 == 0) sfx_at(SFX_GROWL, m->x, m->y + 1.0f, m->z);
                m->pad0 = 1;
            } else if (d2 > 20.0f * 20.0f) m->pad0 = 0;
            /* sunlight burns, and so does a sun stone's light */
            if (frame % (rain >= STORM_RAIN ? 30 : 10) == 0 && ((sky_S >= 6 && sky_at(ffloor(m->x), ffloor(m->y + 1.0f), ffloor(m->z)) == 0) || sun_near(m->x, m->z, 8))) {
                m->hp--; m->hurt = 4;
                if (m->hp <= 0) { kill(m, false); continue; }
            }
        } else if (m->type == MOB_FOX && !m->pet) {
            fox_mind(m, i, frame, dx, dz, d2, wet, &wx, &wz, &sp);
        } else if (m->pet && !M.pets[m->pet - 1].sit) {
            /* like a Minecraft wolf: wander near you, start following when you are far, stop when close */
            int p = m->pet - 1, bond = M.pets[p].bond;
            bool pwet = get(ffloor(P.x), ffloor(P.y + 0.3f), ffloor(P.z)) == WATER;
            float far = bond >= BOND_GLOW && dark ? 3.0f : bond >= BOND_CLOSE ? 4.0f : 5.0f, near = bond >= BOND_CLOSE ? 1.6f : 2.2f;
            if (afloat && !pwet) m->flee = 1;                     /* in the water while you are on land: get out, however close */
            else if (d2 > far * far) m->flee = 1; else if (d2 < near * near) m->flee = 0;
            if (m->flee || !still) { m->fed = 0; rest[p] = 0; trick_t[p] = 0; }   /* off again */
            if (m->flee) {
                float inv = isqrt_f(d2);
                wx = dx * inv; wz = dz * inv; sp = d2 > 8.0f * 8.0f ? 0.15f : 0.09f;
            } else if (bond >= BOND_REST && walks(m->type) && still >= 8 * TARGET_FPS && rest[p] != 2 && (rest[p] == 1 || rest_find(p))) {
                float rx = rest_x[p] + 0.5f - m->x, rz = rest_z[p] + 0.5f - m->z, r2 = rx * rx + rz * rz;
                if (!m->fed && r2 > 0.5f * 0.5f && rest_t[p] < 5 * TARGET_FPS) {   /* walks over to it (5 s at most) ... */
                    float inv = isqrt_f(r2);
                    wx = rx * inv; wz = rz * inv; sp = 0.05f;
                    rest_t[p]++;
                } else if (!m->fed) {                          /* ... and lies down by it, facing you */
                    m->fed = 1; trail(TK_PET, p | PA_REST << 2);
                }
                if (m->fed) { m->mx = dx; m->mz = dz; }
            } else if (bond >= BOND_TRICK && still >= 4 * TARGET_FPS && d2 < 4.0f * 4.0f && (trick_t[p] || (ground && (still + (uint32_t)i * 53u) % (7u * TARGET_FPS) == 0))) {
                if (!trick_t[p]) {                             /* the trick: a spin in a high hop */
                    trick_t[p] = 24; m->vy = 0.22f;
                    if (!(tricked >> p & 1)) { tricked |= (uint8_t)(1 << p); trail(TK_PET, p | PA_TRICK << 2); }
                    sfx_at(SFX_BOOP, m->x, m->y + 0.5f, m->z);
                }
                trick_t[p]--;
                if (trick_t[p] > 16) { m->mx = -dz; m->mz = dx; }        /* one side, */
                else if (trick_t[p] > 8) { m->mx = dz; m->mz = -dx; }    /* the other, */
                else { m->mx = dx; m->mz = dz; }                         /* and you */
                if (!trick_t[p]) m->love = 20;
            } else {
                if (m->think-- <= 0) {
                    uint32_t r = hash4((int)frame, i, 2, 96);
                    m->think = 50 + (int)(r % 90);
                    float a = (float)(r >> 8 & 1023) * (2 * PI_F / 1024);
                    bool walk = (r >> 20) % 3 == 0;
                    m->mx = walk ? fcos(a) : 0; m->mz = walk ? fsin(a) : 0;
                }
                wx = m->mx; wz = m->mz; sp = (wx != 0 || wz != 0) ? 0.03f : 0;
                if (sp > 0 && !mob_blocked(m, m->x + wx * 0.6f, m->y - 1.1f, m->z + wz * 0.6f)) {   /* an edge or water ahead: do not wander off it */
                    wx = wz = 0; sp = 0; m->mx = m->mz = 0;
                }
            }
            for (int j = 0; j < MAX_MOBS; j++) {               /* do not stand on one another */
                const mob_t *o = &mobs[j];
                if (j == i || !o->type) continue;
                float ex = m->x - o->x, ez = m->z - o->z, e2 = ex * ex + ez * ez;
                if (e2 < 1.2f * 1.2f) { float inv = isqrt_f(e2 + 0.001f); m->kx += ex * inv * 0.02f; m->kz += ez * inv * 0.02f; }
            }
        } else if (m->pet) {
            m->mx = dx; m->mz = dz;                            /* sitting: look at the player */
            m->flee = 0;                                       /* a follow that was cut short must not count as stuck and teleport it to you */
        } else {
            if (m->think-- <= 0) {
                uint32_t r = hash4((int)frame, i, 1, 95);
                m->think = 40 + (int)(r % 80);
                float a = (float)(r >> 8 & 1023) * (2 * PI_F / 1024);
                bool walk = wet || (r >> 20) % (mob_old(m) ? 9 : 3) > (mob_old(m) ? 5 : 0);   /* swimming: keep going to a shore; old: rests two times in three */
                m->mx = walk ? fcos(a) : 0; m->mz = walk ? fsin(a) : 0;
                if (rain >= SHELTER_RAIN && !wet && shelter(m)) m->think = 30;
            }
            if (rain < SHELTER_RAIN) m->best = 0;
            wx = m->mx; wz = m->mz; sp = (m->type == MOB_BUNNY ? 0.03f : 0.035f) * kind_speed(m->type, gene_of(m)) * (mob_old(m) ? 0.5f : 1.0f);
            if (m->type == MOB_BOAR && !m->dying && hash4((int)frame, i, 2, 96) % 420 == 0)   /* a content grunt now and then, lower than its hurt one */
                call(m, -4);
            if (mob_young(m)) {                                /* a young one keeps to its mother, or to the nearest grown one of its kind */
                const mob_t *mo = m->pad1 ? &mobs[m->pad1 - 1] : NULL;
                if (!mo || mo->type != m->type || mo->pet || mo->dying || mob_young(mo)) {
                    mo = NULL; float best = 8.0f * 8.0f;
                    for (int j = 0; j < MAX_MOBS; j++) {
                        const mob_t *o = &mobs[j];
                        float ex = o->x - m->x, ez = o->z - m->z;
                        if (j != i && o->type == m->type && !o->pet && !o->dying && !mob_young(o) && ex * ex + ez * ez < best) { best = ex * ex + ez * ez; mo = o; m->pad1 = (uint8_t)(j + 1); }
                    }
                }
                float ex = mo ? mo->x - m->x : 0, ez = mo ? mo->z - m->z : 0, e2 = ex * ex + ez * ez;
                if (e2 > 1.5f * 1.5f) { float inv = isqrt_f(e2); wx = ex * inv; wz = ez * inv; sp = 0.045f; }
            }
            if (m->type == MOB_BUNNY || m->type == MOB_BOAR) wary(m, frame, dx, dz, d2, pace, &sp);
            if (m->flee) {
                m->flee--;
                float inv = isqrt_f(d2 + 0.001f);
                wx = -dx * inv; wz = -dz * inv; sp = 0.11f * kind_speed(m->type, m->gene);
            }
            if (m->pad0 & 64) {                                 /* sent to cover: away from you at a trot, to be out of your sight */
                float inv = isqrt_f(d2 + 0.001f);
                wx = -dx * inv; wz = -dz * inv; sp = 0.07f * kind_speed(m->type, m->gene);
            }
            for (int j = 0; j < MAX_MOBS; j++) {               /* a fox near: away from it, as fast as its age lets it */
                const mob_t *o = &mobs[j];
                float ex = m->x - o->x, ez = m->z - o->z, e2 = ex * ex + ez * ez;
                float fear = (plan_of(o) == KP_STALKER ? CAT_SEEN : FOX_FEAR) * (m->pad2 & WARY_CALLED ? WARY_CALL_K : 1.0f);   /* a stalker in the wood is seen late; the birds' scold tells of it sooner */
                if (o->type != MOB_FOX || o->pet || o->dying || e2 > fear * fear) continue;
                float inv = isqrt_f(e2 + 0.001f);
                wx = ex * inv; wz = ez * inv; m->mx = wx; m->mz = wz;
                sp = (plan_of(m) == KP_HOPPER ? 0.105f : plan_of(m) == KP_RUNNER ? 0.12f : 0.095f) * kind_speed(m->type, m->gene) * (mob_young(m) ? 0.7f : mob_old(m) ? 0.5f : 1.0f);   /* a runner's long legs outrun a fox */
            }
            float fx, fz;
            if ((m->type == MOB_BUNNY || m->type == MOB_BOAR) && storm_fire_near(m->x, m->z, FLEE_FIRE, &fx, &fz)) {   /* a fire near: away from it at a run, as animals flee a wildfire */
                float ex = m->x - fx, ez = m->z - fz, inv = isqrt_f(ex * ex + ez * ez + 0.001f);
                wx = ex * inv; wz = ez * inv; sp = 0.11f; m->mx = wx; m->mz = wz;
            }
        }
        if (m->pet && m->shake) sp = 0;                        /* stands still while shaking */
        if (gloom_ways && sp > 0 && m->type == MOB_GLOOM && !m->pad3 && !m->pet && !m->dying) gloom_steer(m, i, frame, d2, &wx, &wz);
        if (sp > 0) { m->mx = wx; m->mz = wz; }
        if (m->type == MOB_BUNNY && plan_of(m) == KP_HOPPER && sp > 0 && ground && m->vy == 0) m->vy = 0.17f;   /* hoppers hop; a digger scurries */
        float ox = m->x, oz = m->z;
        mob_walk(m, wx * sp + m->kx, 0, ground, wet);
        mob_walk(m, 0, wz * sp + m->kz, ground, wet);
        if (m->pet && m->pad1 && !afloat && ground && !m->dying && !m->shake && m->wett && (m->x - ox) * (m->x - ox) + (m->z - oz) * (m->z - oz) < 1e-4f) {
            m->shake = 30; m->pad1 = 0; sfx_at(SFX_BOOP, m->x, m->y + 0.5f, m->z);         /* out of the water and standing still: shake */
        }
        if (m->pet && m->flee) {                               /* following but not getting anywhere, or swimming: bring it to dry land */
            float mx = m->x - ox, mz = m->z - oz;
            bool swim_with = afloat && get(ffloor(P.x), ffloor(P.y + 0.3f), ffloor(P.z)) == WATER;   /* swimming together is fine */
            if (swim_with || (ground && mx * mx + mz * mz > 1e-4f)) m->stuck = 0;   /* only solid footing counts as getting somewhere */
            else if (++m->stuck > 90) {
                pet_land(m->pet - 1, m->type, &m->x, &m->y, &m->z);
                m->vy = 0; m->stuck = 0;
            }
        } else if (m->pet) m->stuck = 0;
        m->kx *= 0.7f; m->kz *= 0.7f;
        if (m->kx * m->kx + m->kz * m->kz < 1e-4f) m->kx = m->kz = 0;

        /* fall, swim */
        if (wet) { if (m->vy < 0.08f) { m->vy += 0.02f; if (m->vy > 0.08f) m->vy = 0.08f; } }   /* a hop keeps its speed */
        else { m->vy -= 0.032f; if (m->vy < -0.8f) m->vy = -0.8f; }
        if (mob_blocked(m, m->x, m->y + m->vy, m->z)) {
            if (m->vy < 0) m->y = (float)(ffloor(m->y + m->vy) + 1);
            m->vy = 0;
        } else m->y += m->vy;
        if (m->y < 1) {
            if (m->pet) { m->y = P.y; m->x = P.x; m->z = P.z; m->vy = 0; }
            else { m->type = 0; continue; }
        }
        if (m->pet) { pet_t *pt = &M.pets[m->pet - 1]; pt->x = m->x; pt->y = m->y; pt->z = m->z; }
    }
}

/* The mob under the crosshair within reach: ray against its box. */
int mob_aimed(float reach, float *dist)
{
    float cp = fcos(P.pitch);
    float o[3] = {P.x, P.y + 1.6f + P.bob_y, P.z}, d[3] = {fcos(P.yaw) * cp, fsin(P.pitch), fsin(P.yaw) * cp};
    int best = -1;
    float bt = reach;
    for (int i = 0; i < MAX_MOBS; i++) {
        const mob_t *m = &mobs[i];
        if (!m->type || m->dying) continue;
        float w = mob_w(m) + 0.1f;
        float lo[3] = {m->x - w, m->y, m->z - w}, hi[3] = {m->x + w, m->y + mob_h(m), m->z + w};
        float tn = 0, tf = bt;
        bool ok = true;
        for (int a = 0; a < 3 && ok; a++) {
            if (d[a] == 0) { ok = o[a] >= lo[a] && o[a] <= hi[a]; continue; }
            float inv = 1.0f / d[a], t0 = (lo[a] - o[a]) * inv, t1 = (hi[a] - o[a]) * inv;
            if (t0 > t1) { float t = t0; t0 = t1; t1 = t; }
            if (t0 > tn) tn = t0;
            if (t1 < tf) tf = t1;
            ok = tn <= tf;
        }
        if (ok && tn < bt) { bt = tn; best = i; }
    }
    *dist = bt;
    return best;
}

/* What the view depends on: mobs that could be on screen. */
/* The idle: a creature standing still blinks, for 4 frames in every 96, each on its own beat (by where it stands). */
bool mob_blinks(const mob_t *m)
{
    if (!m->type || m->dying || m->mx != 0 || m->mz != 0) return false;
    uint32_t beat = (uint32_t)ffloor(m->x * 4.0f) * 29u + (uint32_t)ffloor(m->z * 4.0f) * 13u;
    return (M.frames + beat) % 96u < 4u;
}

uint32_t mobs_sig(void)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < MAX_MOBS; i++) {
        const mob_t *m = &mobs[i];
        if (!m->type) continue;
        float dx = m->x - P.x, dz = m->z - P.z;
        if (dx * dx + dz * dz > (float)(LK_MAX_DIST + 2) * (LK_MAX_DIST + 2)) continue;
        uint32_t v[7];
        memcpy(v, &m->x, 4); memcpy(v + 1, &m->y, 4); memcpy(v + 2, &m->z, 4);
        memcpy(v + 3, &m->mx, 4); v[4] = (m->hurt ? 1u : 0u) | (uint32_t)m->dying << 1 | (uint32_t)m->shake << 9 | (uint32_t)(m->wett >> 3) << 14 | (uint32_t)mob_blinks(m) << 24; v[5] = m->type | (uint32_t)m->gene << 8 | (uint32_t)m->home << 16 | (uint32_t)m->body << 24;
        v[6] = (m->pet ? M.pets[m->pet - 1].hat + 1u : 0u) | (m->love ? 64u + (m->love & 8) : 0u)
             | (m->pet && M.pets[m->pet - 1].bond >= BOND_GLOW ? 128u : 0u) | (m->pet && m->fed ? 256u : 0u);
        for (int k = 0; k < 7; k++) h = (h ^ v[k]) * 16777619u;
    }
    return h;
}

size_t mobs_ram(void) { return sizeof mobs + sizeof mobs_calls + sizeof sun_xz + sizeof nsun + sizeof sun_ver + sizeof tension + sizeof rain_night + sizeof moon_night + sizeof wave_log + sizeof wave_hold + sizeof calm_t + sizeof pf_n + sizeof pf_at + sizeof pf_path; }
