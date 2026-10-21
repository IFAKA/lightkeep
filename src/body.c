/*
 * body.c - your body's heat and wetness (milestone 16, WORLD.md 5.1), as Cataclysm: DDA's body heat: what you feel
 * (the air by place, season and hour, the wind where open, wet clothes, the sun, a fire's light near, a roof,
 * walking) sets a heat the body drifts to, half the way in 30 game minutes. A chill stops healing; deep cold wears
 * a heart away each 16 game minutes (dry, still and in the open: under -10 C; soaked: under +5 C). Rain and water wet you; warmth, the sun and the wind dry you; wet makes the
 * cold worse. Signs before any text: your breath in cold air, the hand shivers, drips when wet. Not saved: a
 * loaded world starts you warm and dry. The bands: build/body.
 */
#include "lightkeep.h"

#define GAME_MIN (LK_DAY_LEN / 1440)                       /* frames a game minute */

int16_t body_heat16;
uint8_t body_wet;
int     body_air_hold = BODY_FREE;
static int16_t felt_air;                                   /* the air on your face: the breath shows under 5 C */
static uint8_t body_min, body_hurt_m, body_log = 255;      /* frames into the minute; cold minutes; the state last logged */

/* The open air's heat is the climate's (the season in it) and the hour's (5 C either side of the mean, warmest
   mid-afternoon); under ground it goes to the year's mean, as a cave's air does, the deeper the more. */
int body_air(int x, int y, int z)
{
    clim_t c = climate_at(x, z);
    bool held = body_air_hold != BODY_FREE;
    int open = held ? body_air_hold : c.t + c.a * climate_season() / 256 + (climate_day_heat() - 128) * 5 * DEG / 128;
    int s = sky_at(x, y, z), deep = held ? open : c.t;
    if (s > SKY_R) s = SKY_R + 1;
    return open + (deep - open) * s / (SKY_R + 1);
}

int body_target(const feel_t *f)
{
    int felt = f->air - f->wind - f->wet + f->fire + f->sun + f->roof + f->moving;
    return felt < BODY_COMFY ? felt - BODY_COMFY : 0;
}

int body_step(int heat16, int target)
{
    return heat16 + ((target * 16 - heat16) * 187 >> 13);  /* 1 - 0.5^(1/30) of the way a minute: half in BODY_HALF */
}

int body_dry(int wet, int rain, int soak, int warm)
{
    if (soak > 1) return 255;                              /* in water to the waist: soaked */
    wet += soak * 32 + rain / 8;                           /* wading; rain on you (heavy: soaked in 8 minutes) */
    wet -= 2 + warm / (2 * DEG);                           /* 2 hours to dry in still air, 20 minutes by a fire */
    return wet < 0 ? 0 : wet > 255 ? 255 : wet;
}

/* what you feel where you stand */
static void feel(feel_t *f, bool moving, int px, int py, int pz)
{
    int ey = py + 1, s = sky_at(px, ey, pz), heat = climate_day_heat(), t = 0;
    f->air = body_air(px, ey, pz);
    f->wind = s <= 1 ? 3 * DEG + climate_weather_at(px, pz) * 5 * DEG / 255 : 0;   /* the wind where it reaches you; a storm's more */
    f->wet = body_wet * WET_COLD / 255;                    /* wet clothes */
    if (in_window(px, pz))                                 /* a placed light's fire: 20 C beside it, none 8 blocks off */
        for (int y = py; y <= ey; y++)
            if (y >= 0 && y < WH && cell_light(vox[col_of(px, pz) * WH + y]) > t) t = cell_light(vox[col_of(px, pz) * WH + y]);
    f->fire = t > 3 ? (t - 3) * 5 * DEG : 0;
    f->sun = s == 0 && heat && cloud_al(cloud_kind(px, pz), cloud_at(px, pz)) < CL_SHADOW ? heat * 3 * DEG / 256 : 0;
    f->roof = ey < colh_at(px, pz) ? 2 * DEG : 0;          /* a roof holds your own warmth in */
    f->moving = moving ? 2 * DEG : 0;                      /* walking warms */
}

static void body_minute(bool moving, int soak)
{
    int px = ffloor(P.x), py = ffloor(P.y), pz = ffloor(P.z);
    feel_t f;
    feel(&f, moving, px, py, pz);
    felt_air = (int16_t)f.air;
    int rain = f.roof || climate_snowing() ? 0 : climate_wet();   /* snow does not soak you as rain does */
    body_wet = (uint8_t)body_dry(body_wet, rain, soak, f.fire + f.sun + (f.air > BODY_COMFY ? (f.air - BODY_COMFY) / 2 : 0));
    body_heat16 = (int16_t)body_step(body_heat16, body_target(&f));
    int st = body_state();
    if (st == BS_COLD && S.nights != NIGHTS_NONE) {        /* peaceful: the cold only shivers */
        if (++body_hurt_m >= (S.nights == NIGHTS_GENTLE ? 2 * BODY_HURT : BODY_HURT)) { body_hurt_m = 0; player_hurt(1, 0, 0, HC_COLD); }
    } else body_hurt_m = 0;
    int log = st | (body_wet > WET_DRIP) << 2;
    if (log != body_log) { trail(TK_BODY, log | (f.roof > 0) << 3 | (f.fire > 0) << 4 | (f.wind > 0) << 5); body_log = (uint8_t)log; }
}

void body_tick(bool moving, int soak)
{
    if (++body_min >= GAME_MIN) { body_min = 0; body_minute(moving, soak); }
    float ex = P.x + fcos(P.yaw) * 0.6f, ez = P.z + fsin(P.yaw) * 0.6f;
    if (felt_air < T_FREEZE + 5 * DEG && M.frames % 80 == 0 && soak < 2) fx_body(ex, P.y + 1.25f, ez, 0);   /* your breath, under the eye */
    if (body_wet > WET_DRIP && M.frames % (body_wet > 200 ? 24 : 50) == 7) fx_body(ex, P.y + 1.75f, ez, 1);   /* a drip off your hair, across the top of the view */
}

void body_reset(void) { body_heat16 = 0; body_wet = 0; body_min = 0; body_hurt_m = 0; body_log = 255; felt_air = 255; }

size_t body_ram(void) { return sizeof body_heat16 + sizeof body_wet + sizeof body_air_hold + sizeof felt_air + 3; }
