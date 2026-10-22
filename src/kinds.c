/*
 * kinds.c - a wild one's body and coat from its genes: the shape and colours the sprite is painted with.
 *
 * Every wild grazer is one of its cell's two kinds (eco.c): the smaller kind a hopper (the bunny's way), the bigger a
 * rooter on four legs (the boar's); its trait sets its size within its kind. A hunter is a fox: long legs, a brush of
 * a tail. What it looks like follows rules that animals follow where they live, so the land shows in it:
 *   - Bergmann: the trait already follows the cold (build/eco, build/life r 0.90), so the cold's are bigger.
 *   - Allen: ears and legs are shorter in the cold (an arctic hare's ears against a jackrabbit's, an arctic fox's
 *     against a fennec's).
 *   - Gloger: darker where it is wet, paler where it is dry.
 *   - Background matching: the coat is its ground's colour, sand to loam to forest floor, greyer in the cold; in a
 *     cold land's winter a hopper and a fox turn white (hares and arctic foxes moult by day length, Mills et al.
 *     2013). A fox is rufous where it is mild (a red fox), sand where dry (a fennec), grey in the cold.
 *   - A fox's tail is bushier in the cold (an arctic fox wraps it round its face to sleep).
 *   - Countershading (Thayer): the belly is lighter than the back.
 *   - Eyes: a grazer's on the side of its head, to see round it.
 *   - Domestication (Wilkins et al. 2014): a pet's coat is patched with white.
 * Its call follows its body and land the same way (kind_voice).
 * build/kinds checks each rule moves the look the way it says, and that each fails with its cause switched off.
 */
#include "lightkeep.h"
#include <math.h>

typedef struct { int L, T, E, G, tail, head, fluff, w, h; } shape_t;   /* body length and rows, ears, legs, tail, head */

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

bool kind_drawn(int type) { return type == MOB_BUNNY || type == MOB_BOAR || type == MOB_FOX; }

int kind_home(int x, int z)
{
    clim_t k = climate_at(x, z);
    int c = clampi(((170 - k.t) * 15 + 70) / 140, 0, 15), w = clampi(((k.m - 60) * 15 + 70) / 140, 0, 15);
    return c << 4 | w;
}

static void shape(int type, int gene, int home, shape_t *s)
{
    int c = home >> 4;
    memset(s, 0, sizeof *s);
    s->tail = 1;
    if (type == MOB_BUNNY) {                                   /* a hopper: long ears where it is warm, a scut */
        s->L = 3 + gene * 3 / 256; s->T = 3 + (gene >= 170);
        s->E = 1 + (c < 10) + (c < 5); s->G = 1; s->head = 2;
    } else if (type == MOB_FOX) {                              /* a hunter: long legs, big ears where it is warm, a brush */
        s->L = 4 + gene * 3 / 256; s->T = 2 + (gene >= 170);
        s->E = 1 + (c < 8); s->G = 2 + (gene >= 128) - (c >= 10); s->head = 3;
        s->tail = 2 + (c >= 8); s->fluff = c >= 8;
    } else {                                                   /* a rooter: low head, snout, short ears; shaggy in the cold */
        s->L = 5 + gene * 4 / 256; s->T = 2 + gene * 3 / 256;
        s->E = 1; s->G = 2 - (c >= 10); s->head = 3; s->fluff = c >= 10 && gene >= 128;
    }
    s->w = s->tail + s->L + s->head; s->h = s->E + s->T + s->G;
}

void kind_size(int type, int gene, int home, float *bw, float *bh)
{
    shape_t s;
    shape(type, gene, home, &s);
    *bw = (float)s.w / 8.0f; *bh = (float)s.h / 8.0f;          /* the world's 8 texels a block */
}

static void mix(uint8_t *c, int r, int g, int b, int k)        /* c toward r, g, b by k / 16 */
{
    c[0] = (uint8_t)(c[0] + (r - c[0]) * k / 16); c[1] = (uint8_t)(c[1] + (g - c[1]) * k / 16); c[2] = (uint8_t)(c[2] + (b - c[2]) * k / 16);
}

void kind_look(int type, int gene, int home, int season, bool pied, kind_look_t *k)
{
    (void)pied;
    shape_t s;
    shape(type, gene, home, &s);
    k->w = (uint8_t)s.w; k->h = (uint8_t)s.h; k->legs = (uint8_t)s.G;
    k->hx = (int8_t)(s.tail + s.L - 2); k->hy = (int8_t)(s.E - 4);
    int c = home >> 4, w = home & 15;
    uint8_t *a = k->rgb[0];
    /* its ground: sand where dry, loam, then the dark floor of a wet forest (Gloger: the wetter, the darker) */
    if (type == MOB_FOX) {                                     /* a fox: rufous, sand where dry, dark where wet, grey cold */
        a[0] = 196; a[1] = 100; a[2] = 44;
        if (w < 7) mix(a, 214, 176, 112, (7 - w) * 2); else mix(a, 112, 58, 36, (w - 7) * 2);
        mix(a, 150, 148, 146, c * 10 / 15);
    } else {
        if (w < 8) { a[0] = 206; a[1] = 178; a[2] = 128; mix(a, 132, 100, 64, w * 2); }
        else { a[0] = 132; a[1] = 100; a[2] = 64; mix(a, 84, 62, 42, (w - 8) * 2); }
        mix(a, 150, 148, 146, c * 9 / 15);                     /* the cold: greyer */
        if (type == MOB_BOAR) mix(a, 104, 78, 62, 5);          /* a rooter: duller, darker */
    }
    int v = 15 + (gene & 7) - 4;                               /* one a little unlike the next */
    for (int i = 0; i < 3; i++) a[i] = (uint8_t)clampi(a[i] * v / 15, 0, 255);
    if (type != MOB_BOAR && season == WINTER && c >= 10) { a[0] = 236; a[1] = 236; a[2] = 242; }   /* the winter coat */
    memcpy(k->rgb[1], a, 3); mix(k->rgb[1], 245, 238, 225, 9); /* the belly: light (countershading) */
    k->rgb[2][0] = 22; k->rgb[2][1] = 20; k->rgb[2][2] = 24;  /* the eye */
    if (type != MOB_BUNNY) { k->rgb[3][0] = 44; k->rgb[3][1] = 32; k->rgb[3][2] = 30; }  /* snout and hooves; a fox's socks, ear tips */
    else { k->rgb[3][0] = 70; k->rgb[3][1] = 50; k->rgb[3][2] = 48; }                   /* the nose */
    for (int i = 0; i < 3; i++) k->rgb[4][i] = (uint8_t)(a[i] * 13 / 16);              /* legs: the body a shade down */
    k->rgb[5][0] = (uint8_t)(a[0] * 58 / 100); k->rgb[5][1] = (uint8_t)(a[1] * 62 / 100);   /* the shadow side: darker, cooler */
    k->rgb[5][2] = (uint8_t)clampi(a[2] * 72 / 100 + 18, 0, 255);
}

/* Its call. A call's pitch falls with body mass, f ~ M^-0.4 (Fletcher 2004, over insects to elephants): mass goes as
 * the cube of its length, so -14.4 semitones an octave of length; a young one (YOUNG_K the length) calls higher.
 * Where it was born shapes it too (Morton 1975, the acoustic adaptation; Boncoraglio & Saino 2007 find it across
 * birds): in a wet, closed forest a call is lower and purer (leaves scatter the high and the buzzy), on dry open
 * ground higher and buzzier. */
int kind_voice(int type, int gene, int home, bool young, int *open)
{
    float l0 = type == MOB_BUNNY ? 3.0f : type == MOB_FOX ? 4.0f : 5.0f, dl = type == MOB_BOAR ? 4.0f : 3.0f;
    float len = (l0 + dl * (float)gene / 256.0f) / (l0 + dl * 0.5f) * (young ? YOUNG_K : 1.0f);
    int w = home & 15;
    *open = 15 - w;
    return clampi((int)lroundf(-14.4f * log2f(len)) + (7 - w) * 3 / 7, -3, 12);   /* -3: a big call stays over the little speaker's 300 Hz */
}

int pet_gene(const pet_t *p)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < 8 && p->name[i]; i++) h = (h ^ (uint8_t)p->name[i]) * 16777619u;
    return 32 + (int)(h % 192);
}

/* Texel values: 0 none, 1 body, 2 belly, 3 eye, 4 dark, 5 legs, 6 shadow side (kind_look's rgb + 1). */
enum { T_A = 1, T_B, T_C, T_D, T_E, T_F };

void kind_paint(int type, int gene, int home, bool pied, int frame, uint8_t *px)
{
    shape_t s;
    shape(type, gene, home, &s);
    int W = s.w, y0 = s.E, yb = s.E + s.T - 1, yl = yb + 1, tx = s.tail, hx = tx + s.L;
    memset(px, 0, (size_t)(W * s.h));
    #define PUT(x, y, v) do { int x_ = (x), y_ = (y); if (x_ >= 0 && x_ < W && y_ >= 0 && y_ < s.h) px[y_ * W + x_] = (uint8_t)(v); } while (0)
    for (int y = y0; y <= yb; y++)                             /* the body: back, then the belly row, lit under the middle */
        for (int x = tx; x < hx; x++) PUT(x, y, y < yb ? T_A : x > tx && x < hx - 1 ? T_B : T_F);
    PUT(tx, y0, 0);                                            /* a round rump */
    if (pied)                                                  /* a pet's white patches, two texels across */
        for (int y = y0; y < yb; y++) for (int x = tx; x < hx; x++)
            if (px[y * W + x] == T_A && hash4(x >> 1, y >> 1, gene, 71) % 2 == 0) px[y * W + x] = T_B;
    int eye;
    if (type == MOB_BUNNY) {
        PUT(0, y0 + 1, T_B);                                   /* the scut */
        for (int y = y0; y <= y0 + 1; y++) for (int x = hx; x < hx + 2; x++) PUT(x, y, T_A);   /* the head, held up */
        PUT(hx + 1, y0 + 1, T_D);                              /* the nose */
        for (int y = 0; y < s.E; y++) { PUT(hx, y, T_A); if (y) PUT(hx - 1, y, T_F); }   /* the ears: the near one, the far one */
        eye = y0 * W + hx;                                     /* to the side of the head */
        int f0 = tx, f1 = hx - 1;                              /* the feet: a step stretches them, the next gathers them */
        if (frame == 1) { f1 = hx; } else if (frame == 2) { f0 = tx + 1; f1 = hx - 2; }
        PUT(f0, yl, T_E); PUT(f0 + 1, yl, T_E); PUT(f1, yl, T_E);
    } else {
        if (type == MOB_FOX) {
            for (int x = 0; x < tx; x++) { PUT(x, y0, x ? T_A : T_B); if (s.fluff) PUT(x, y0 + 1, x ? T_F : T_B); }   /* the brush, its white tip */
            for (int y = y0 - 1; y <= y0; y++) for (int x = hx; x < hx + 2; x++) PUT(x, y, T_A);   /* the head, held up */
            PUT(hx + 2, y0, T_D); PUT(hx + 1, y0, T_B);        /* the nose, the white muzzle */
            for (int y = 0; y < y0 - 1; y++) { PUT(hx + 1, y, y ? T_A : T_D); PUT(hx, y, T_F); }   /* the ears, black-tipped */
            if (y0 < 2) PUT(hx + 1, 0, T_D);
            eye = (y0 - 1) * W + hx + 1;                       /* forward, by the muzzle */
        } else {
            PUT(0, y0 + 1, T_D);                               /* the tail */
            PUT(hx, y0, T_A); PUT(hx - 1, y0 - 1, T_A);        /* the neck, the ear */
            for (int y = y0 + (s.T > 2); y <= yb; y++) for (int x = hx; x < hx + 2; x++) PUT(x, y, T_A);   /* the head, hung low */
            PUT(hx + 2, yb, T_D);                              /* the snout */
            eye = (y0 + (s.T > 2)) * W + hx + 1;
        }
        int lc[4] = {tx, tx + 2, hx - 3, hx - 1};
        for (int y = yl; y < s.h; y++) for (int k = 0; k < 4; k++) PUT(lc[k], y, y == s.h - 1 && s.G > 1 ? T_D : T_E);
        if (frame == 1 || frame == 2) {                        /* a step: the bottom row's feet apart, then under it */
            for (int x = 0; x < W; x++) PUT(x, s.h - 1, 0);
            int v = s.G > 1 ? T_D : T_E;
            if (frame == 1) { PUT(tx - 1, s.h - 1, v); PUT(tx + s.L / 2 - 1, s.h - 1, v); PUT(tx + s.L / 2, s.h - 1, v); PUT(hx, s.h - 1, v); }
            else { PUT(tx + 1, s.h - 1, v); PUT(hx - 2, s.h - 1, v); }
        }
        if (s.fluff && type == MOB_BOAR) for (int x = tx + 1; x < hx - 1; x += 2) if (!px[yl * W + x]) PUT(x, yl, T_F);   /* a shaggy coat hangs low */
    }
    if (frame != 3) px[eye] = T_C;                             /* the blink: shut */
    #undef PUT
}
