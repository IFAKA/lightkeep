/*
 * sky.h - what sky.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_SKY_H
#define LK_SKY_H

/* ---------- the night sky (sky.c): the real date's moon, stars, a star that falls and can be found ---------- */
void sky_init(void);
int  moon_phase(void);                     /* 0..1023 round the month: 0 new, 512 full */
int  moon_light(void);                     /* at night: 1 a bright full moon in a clear sky, -1 a dark new moon, 0 between */
void sky_tick(uint32_t frame);             /* every frame of play */
void sky_reset(void);                      /* a world was put in: no streak under way */
int  sky_falling(void);                    /* frames of a falling star left, 0 none */
bool sky_fall_dir(float d[3]);             /* where the streak's head is now, as a direction (tests) */
void sky_fall_now(uint32_t frame);         /* a star falls now (tests) */
bool sky_star_where(int *x, int *y, int *z);   /* a fallen star waiting to be found */
void sky_star_text(char *b, int n);        /* "60 BLOCKS AHEAD, LEFT" (40) */
#ifndef GIFT_ODDS
#define GIFT_ODDS 54000                    /* a present's chance each frame out under the sky by day: one in about 30 minutes (build/balance) */
#endif
void sky_gift_now(uint32_t frame);         /* a present comes down now (tests) */
bool sky_gift_where(int *x, int *y, int *z);   /* a present waiting to be found (its chest, once put down) */
void sky_gift_text(char *b, int n);        /* "60 BLOCKS AHEAD, LEFT" (40) */
bool sky_gift_chest(int x, int y, int z);  /* the last found present's chest */
int  sky_gifts_found(void);
void sky_clear(void);                      /* a new world: no present */
bool sky_save(void);                       /* the present: a section after the lands */
void sky_load(bool there);
size_t sky_size(void);
uint32_t sky_sig(void);                    /* what the view depends on */
void sky_setup(const float f[3], const float r[3], const float u[3], float th, float tv, uint16_t skyc, bool map, bool under);
size_t sky_ram(void);
uint16_t blend565_(uint16_t c, uint16_t sc, int f);   /* c toward sc by f of 32 (render.c) */
extern bool     sky_on;
extern uint8_t  sky_mj0[RW], sky_mj1[RW], sky_mg0[RW], sky_mg1[RW], sky_sj[RW][3], sky_sn[RW], sky_ci[RW];   /* sky_ci: the column holds the moon or a star */
extern uint16_t sky_moon_c, sky_star_c[2];
extern bool     sky_bow;                   /* by day a rainbow stands: sky_sj[i][0..1] bound its rows (sky_bw its ring) */
extern uint8_t  sky_bow_a;
extern float    sky_bw[5];                 /* its ring on the ray grid (sky.c bow) */
#define BOW_K0   0.5349f                   /* cos^2 of 43 degrees: the red edge (real 42.4; a little wider, to be seen on a small screen) */
#define BOW_K1   0.5868f                   /* cos^2 of 40 degrees: the violet edge (real 40.6) */
extern const uint16_t sky_bow_c[6];
extern uint8_t  sky_au_b, sky_au_a[8];     /* the northern lights: their lower row; strength by ray (sky_ci >= 2: their top + 2) */
int  sky_aurora(void);                     /* the northern lights tonight where you are: 0 none .. 256 */
#define ECL_MOON 1
#define ECL_SUN  2
#define ECL_RING 3
int  sky_eclipse(void);                    /* today's eclipse on its real date: 0, ECL_MOON (tonight's), ECL_SUN (today's, total) or ECL_RING (annular) */
int  sky_eclipse_now(void);                /* how far it is now, 0..256 (total) */
int  sky_bow_left(void);                   /* frames of a rainbow left (tests) */
void sky_bow_now(void);                    /* a rainbow now (tests) */
extern bool  sky_halo;                     /* the sun or moon is up: its 22-degree halo's centre and radius on the ray grid */
extern float sky_hi, sky_hj, sky_hr;
static inline int au_tri(unsigned x) { x &= 63; return (int)(x < 32 ? x : 63 - x); }   /* a triangle wave 0..31, period 64 */
static inline uint16_t sky_px(int i, int j, uint16_t col)   /* a ray that met the sky at (i, j): compares only, no call in the hot loop */
{
    if (!sky_ci[i]) return col;                            /* most columns: one byte */
    if (j >= sky_mj0[i] && j <= sky_mj1[i]) {              /* the disc: lit outside its band, or inside it when the band is the lit part */
        int g0 = sky_mg0[i];
        bool in_band = j >= (g0 & 127) && j <= sky_mg1[i];
        if (in_band == (g0 >> 7)) return sky_moon_c;
    }
    if (sky_ci[i] >= 2 && j >= sky_ci[i] - 2 && j <= sky_au_b + 1) {   /* the northern lights: a wavy bright foot, rays in drifting patches, pink top, stars through */
        int top = sky_ci[i] - 2, bot = sky_au_b - 2 + (au_tri(i * 3 + sky_au_a[2]) >> 3);   /* the foot waves by 4 rows */
        if (j <= bot) {
            int t = (j - top) * 32 / (bot - top + 1);          /* 0 at the top .. 31 at the foot */
            int patch = au_tri(i * 2 + sky_au_a[0]) + au_tri(i * 3 + 64 - sky_au_a[1]);   /* 0..62: broad patches sliding both ways */
            int amp = (6 + patch + ((i * 37 ^ i >> 1) & 7)) * sky_au_a[7] >> 8;          /* and a ray's own 0..7 on top */
            int a = amp * (12 + (t * t >> 4)) >> 5;            /* dim at the top, bright at a sharp foot */
            uint16_t c = t < 5 ? RGB565(215, 70, 140) : t < 11 ? RGB565(120, 190, 150) : t > 28 ? RGB565(150, 255, 190) : RGB565(70, 245, 140);
            col = blend565_(col, c, a > 32 ? 32 : a);
        }
    }
    const uint8_t *sj = sky_sj[i];                         /* unused rows are 255: no loop */
    if (sky_bow) {                                         /* by day: the rainbow, red outside to violet inside */
        if (j < sj[0] || j > sj[1]) return col;
        float d = sky_bw[0] + sky_bw[1] * (float)i + sky_bw[2] * (float)j, x = sky_bw[3] * ((float)i - (RW - 1) * 0.5f), y = sky_bw[4] * ((float)j - (RH - 1) * 0.5f);
        float q = 1 + x * x + y * y, dd = d * d;           /* cos^2 of the ray's angle from the point opposite the sun: dd / q */
        if (d <= 0 || dd < BOW_K0 * q || dd > BOW_K1 * q) return col;
        int k = (int)((dd / q - BOW_K0) * (6 / (BOW_K1 - BOW_K0)));
        return blend565_(col, sky_bow_c[k > 5 ? 5 : k], sky_bow_a);
    }
    if ((sj[0] & 127) == j) return sky_star_c[sj[0] >> 7];
    if ((sj[1] & 127) == j) return sky_star_c[sj[1] >> 7];
    if ((sj[2] & 127) == j) return sky_star_c[sj[2] >> 7];
    return col;
}

#endif /* LK_SKY_H */
