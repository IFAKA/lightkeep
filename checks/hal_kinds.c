/*
 * hal_kinds.c - a wild one's looks from its genes (kinds.c): each rule moves the look the way it says.
 *
 *   texels   every gene and land: the world's 8 texels a block, within KIND_W x KIND_H, a step and a blink
 *   bergmann a bigger gene is never a smaller body, and the biggest is bigger than the smallest
 *   allen    a hopper's ears, a rooter's legs, a fox's ears and legs are shorter in the cold
 *   brush    a fox's tail is longer and bushier in the cold
 *   gloger   wetter is darker, drier paler
 *   ground   a dry land's coat is nearer sand than a wet land's
 *   winter   a cold land's hopper and fox are white in winter only; a warm land's never; a rooter never
 *   belly    the belly is lighter than the back (countershading); the shadow side cooler and darker
 *   eyes     a grazer's eye is on the side of its head, not at its front
 *   telfer   a runner's legs are longer in a snowy land (Telfer & Kelsall 1984)
 *   pet      a pet's coat has white patches; a wild one's none
 *   variety  the lands make many looks: over 36 lands x 3 kinds x 8 genes, at least 150 differ
 *   voice    a call is lower the bigger the body (the smallest gene's 4 semitones over the biggest's), higher the
 *            young (6); lower where wet and closed than where dry and open (2); through the sound itself: its voices'
 *            pitch follows, and more of them are rough (noise, pulses) in the open than in a forest
 *   plans    one skeleton, seven body plans from the land: every plan comes up in a world (each at least 3% of its
 *            role's land), the two grazers of one land are never one plan
 *   readable each plan's outline at true size (bottom-left, as on screen): any two of different plans differ by at
 *            least 8 texels (R2), the nearest outline to each is its own plan's (R1), a step's frames too (R4), no lone
 *            texel and no hole (R6); control: with the parts over the back cut off (ears, horns, neck, a held-up head)
 *            R2 fails, so the check sees the parts that make a plan
 *
 * usage: build/kinds [sheet.ppm [plans.ppm [lands.ppm]]]   (exit status 1 on a failure; a picture of the kinds by land, and of the plans)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

static int checks, fails;
static int spy_n, spy_rough; static double spy_lf;
static void spy(int wave, float f0, float f1, int pitched) { (void)f1; (void)pitched; spy_n++; spy_rough += wave != 1 && wave != 2; spy_lf += log2(f0); }   /* audio.c: 1 tri, 2 sine */
uint32_t hal_time_us(void) { return 0; }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define NT 3
static const int types[NT] = {MOB_BUNNY, MOB_BOAR, MOB_FOX};
/* each plan's type and a land of its own (mild, its wetness in its band) */
static const int pl_type[KP_N] = {MOB_BUNNY, MOB_BUNNY, MOB_BOAR, MOB_BOAR, MOB_BOAR, MOB_FOX, MOB_FOX};
static const int pl_home[KP_N] = {7 << 4 | 8, 12 << 4 | 4, 7 << 4 | 2, 7 << 4 | 7, 7 << 4 | 12, 7 << 4 | 6, 7 << 4 | 12};

/* The gene nearest g0 whose wild one is plan p in both lands with traits within 8 (a land's two kinds and the jitter
   would otherwise set two lands' apart by more than the rule being checked); g0 if none. */
#define NSIZE 5                 /* the sizes of a plan a player has met: a big one is drawn bigger, at the world's 8 texels a block */
#define NPROTO (3 * NSIZE)
static int like(int type, int g0, int h1, int h2, int p)
{
    for (int d = 0; d < 256; d++) for (int s = -1; s <= 1; s += 2) {
        int g = g0 + s * d;
        if (g < 0 || g > 255) continue;
        int a = kind_trait(type, g, h1), b = kind_trait(type, g, h2);
        if (kind_body(type, g, h1) == p && kind_body(type, g, h2) == p && (a > b ? a - b : b - a) <= 8) return g;
    }
    return g0;
}
static const char *tname[NT] = {"hopper", "rooter", "fox"};
static int value(const uint8_t *c) { return (c[0] * 54 + c[1] * 183 + c[2] * 18) / 255; }
static int count(const uint8_t *px, int n, int v) { int k = 0; for (int i = 0; i < n; i++) k += px[i] == v; return k; }
static int dist2(const uint8_t *a, int r, int g, int b) { return (a[0] - r) * (a[0] - r) + (a[1] - g) * (a[1] - g) + (a[2] - b) * (a[2] - b); }

#define SC 4
#define CW (KIND_W * SC + 8)
#define CH (KIND_H * SC + 8)
static uint8_t sheet[NT * 6 * CH][12 * CW][3];
static void put(int ox, int oy, const kind_look_t *k, const uint8_t *px)
{
    for (int y = 0; y < k->h; y++) for (int x = 0; x < k->w; x++) {
        int v = px[y * k->w + x];
        if (!v) continue;
        for (int j = 0; j < SC; j++) for (int i = 0; i < SC; i++) memcpy(sheet[oy + y * SC + j][ox + x * SC + i], k->rgb[v - 1], 3);
    }
}

#define NMASK 4096
static uint8_t mm[NMASK][KIND_H][KIND_W], mplan[NMASK], fm[4 * NMASK][KIND_H][KIND_W], fplan[4 * NMASK]; static int nf, na;
static uint8_t am[2 * NMASK][KIND_H][KIND_W], aplan[2 * NMASK];   /* every one met, frame 0 */
static void show(const char *what, uint8_t a[KIND_H][KIND_W])   /* an outline that broke a rule, once per kind of break */
{
    printf("  %s\n", what);
    for (int y = 0; y < KIND_H; y++) { printf("    "); for (int x = 0; x < KIND_W; x++) putchar(a[y][x] ? '#' : '.'); putchar('\n'); }
}
static int mdist(uint8_t a[KIND_H][KIND_W], uint8_t b[KIND_H][KIND_W], int from)   /* texels in one outline, not the other */
{
    int d = 0;
    for (int y = from; y < KIND_H; y++) for (int x = 0; x < KIND_W; x++) d += a[y][x] != b[y][x];
    return d;
}

int main(int argc, char **argv)
{
    runner_init();
    kind_look_t k;
    uint8_t px[KIND_W * KIND_H], p2[KIND_W * KIND_H];

    /* ---------- texels ---------- */
    int bad = 0, still = 0;
    for (int t = 0; t < NT; t++) for (int g = 0; g < 256; g += 5) for (int h = 0; h < 256; h += 17) for (int s = 0; s < 4; s++) {
        kind_look(types[t], g, h, s, false, &k);
        float bw, bh;
        kind_size(types[t], g, h, &bw, &bh);
        bad += k.w > KIND_W || k.h > KIND_H || fabsf(bw - fmaxf(0.3f, 0.35f * cbrtf(kind_kg(g)))) > 0.01f || fabsf(bh * k.w - bw * k.h) > 0.01f || k.legs < 1;
        kind_paint(types[t], g, h, false, 0, px);
        for (int f = 1; f <= 3; f++) { kind_paint(types[t], g, h, false, f, p2); still += !memcmp(px, p2, (size_t)(k.w * k.h)); }
    }
    printf("texels: %d bodies off the grid or too big, %d frames the same as the still one\n", bad, still);
    CHECK(bad == 0, "within %dx%d, as long as its mass (0.35 M^1/3), its shape kept (%d)", KIND_W, KIND_H, bad);
    CHECK(still == 0, "a step and a blink each change it (%d the same)", still);

    /* ---------- bergmann ---------- */
    for (int t = 0; t < KP_N; t++) {
        int down = 0; float a0 = 0, a1 = 0, prev = 0;
        CHECK(kind_plan(pl_type[t], pl_home[t]) == t, "%s: its land makes it", kind_plan_name[t]);
        for (int g = 0; g < 256; g++) {
            float bw, bh;
            kind_size(pl_type[t], g, pl_home[t], &bw, &bh);
            float a = bw;                                      /* its length: from its mass */
            if (g && a < prev) down++;
            if (!g) a0 = a;
            a1 = prev = a;
        }
        printf("bergmann: a %s %.2f to %.2f blocks long from gene 0 to 255\n", kind_plan_name[t], a0, a1);
        CHECK(down == 0 && a1 > a0 * 1.2f, "%s: bigger with its gene (%d steps down, %.2f to %.2f)", kind_plan_name[t], down, a0, a1);
    }

    /* ---------- allen (a warm one and a cold one of one plan and one trait: only the cold differs) ---------- */
    int ga = like(MOB_BUNNY, 128, 2 << 4 | 8, 13 << 4 | 8, KP_HOPPER);
    kind_paint(MOB_BUNNY, ga, 2 << 4 | 8, false, 0, px); kind_look(MOB_BUNNY, ga, 2 << 4 | 8, SUMMER, false, &k);
    int ear_w = 0; for (int y = 0; y < k.h && !px[y * k.w + 1]; y++) ear_w++;   /* rows above the body (its rump's column) */
    kind_paint(MOB_BUNNY, ga, 13 << 4 | 8, false, 0, px); kind_look(MOB_BUNNY, ga, 13 << 4 | 8, SUMMER, false, &k);
    int ear_c = 0; for (int y = 0; y < k.h && !px[y * k.w + 1]; y++) ear_c++;
    ga = like(MOB_BOAR, 200, 2 << 4 | 12, 13 << 4 | 12, KP_ROOTER);
    kind_look(MOB_BOAR, ga, 2 << 4 | 12, SUMMER, false, &k); int leg_w = k.legs;
    kind_look(MOB_BOAR, ga, 13 << 4 | 12, SUMMER, false, &k); int leg_c = k.legs;
    printf("allen: a hopper's ears %d rows warm, %d cold; a rooter's legs %d warm, %d cold\n", ear_w, ear_c, leg_w, leg_c);
    CHECK(ear_w > ear_c, "ears shorter in the cold (%d, %d)", ear_w, ear_c);
    CHECK(leg_w > leg_c, "legs shorter in the cold (%d, %d)", leg_w, leg_c);
    int fe[2], fl[2], ft[2];
    for (int c = 0; c < 2; c++) {                              /* a fox: ears above the head's top, legs, the brush's texels */
        int h = (c ? 13 : 2) << 4 | 6, gf = like(MOB_FOX, 200, 2 << 4 | 6, 13 << 4 | 6, KP_PURSUER);
        kind_look(MOB_FOX, gf, h, SUMMER, false, &k); kind_paint(MOB_FOX, gf, h, false, 0, px);
        int top = k.h; for (int i = 0; i < k.w * k.h; i++) if (px[i] && i / k.w < top) top = i / k.w;
        int head = 0; while (head < k.h && !px[head * k.w + k.w - 2]) head++;   /* the ear's column, from the top */
        int body = 0; while (body < k.h && !px[body * k.w + k.w / 2]) body++;
        fe[c] = body - top; fl[c] = k.legs;
        int leg = 0; while (leg < k.w && !px[(k.h - 1) * k.w + leg]) leg++;   /* the hind leg: the brush is behind it */
        ft[c] = 0; for (int y = 0; y < k.h; y++) for (int x = 0; x < leg; x++) ft[c] += px[y * k.w + x] != 0;
        (void)head;
    }
    printf("allen: a fox's ears %d rows over its back warm, %d cold; legs %d warm, %d cold; brush: %d texels warm, %d cold\n", fe[0], fe[1], fl[0], fl[1], ft[0], ft[1]);
    CHECK(fe[0] > fe[1], "a fox's ears shorter in the cold (%d, %d)", fe[0], fe[1]);
    CHECK(fl[0] > fl[1], "a fox's legs shorter in the cold (%d, %d)", fl[0], fl[1]);
    CHECK(ft[1] > ft[0], "a fox's brush bushier in the cold (%d, %d)", ft[0], ft[1]);

    /* ---------- telfer ---------- */
    ga = like(MOB_BOAR, 128, 3 << 4 | 2, 13 << 4 | 2, KP_RUNNER);
    kind_look(MOB_BOAR, ga, 3 << 4 | 2, SUMMER, false, &k); int run_w = k.legs;
    kind_look(MOB_BOAR, ga, 13 << 4 | 2, SUMMER, false, &k); int run_c = k.legs;
    printf("telfer: a runner's legs %d rows where it is mild, %d in a snowy land\n", run_w, run_c);
    CHECK(run_c > run_w, "a runner's legs longer in the snow (%d, %d)", run_w, run_c);

    /* ---------- gloger, ground ---------- */
    for (int t = 0; t < NT; t++) {
        kind_look(types[t], 128, 6 << 4 | 1, SUMMER, false, &k); int dry = value(k.rgb[0]), sand_d = dist2(k.rgb[0], 206, 178, 128);
        kind_look(types[t], 128, 6 << 4 | 14, SUMMER, false, &k); int wet = value(k.rgb[0]), sand_w = dist2(k.rgb[0], 206, 178, 128);
        printf("gloger: a %s's coat value %d dry, %d wet\n", tname[t], dry, wet);
        CHECK(wet + 20 < dry, "%s: darker where wet (%d, %d)", tname[t], wet, dry);
        CHECK(sand_d < sand_w, "%s: a dry land's coat nearer sand (%d, %d)", tname[t], sand_d, sand_w);
    }

    /* ---------- winter (a cold wet wood's hopper, an open tundra's fox: where build/bodies puts them) ---------- */
    kind_look(MOB_BUNNY, 128, 10 << 4 | 14, WINTER, false, &k); int cw = value(k.rgb[0]);
    kind_look(MOB_BUNNY, 128, 10 << 4 | 14, SUMMER, false, &k); int cs = value(k.rgb[0]);
    kind_look(MOB_BUNNY, 128, 3 << 4 | 8, WINTER, false, &k); int ww = value(k.rgb[0]);
    printf("winter: a cold land's hopper %d in winter, %d in summer; a warm land's %d in winter\n", cw, cs, ww);
    CHECK(cw > 220 && cs < 200 && ww < 200, "white in a cold winter only (%d, %d, %d)", cw, cs, ww);
    kind_look(MOB_FOX, 128, 13 << 4 | 4, WINTER, false, &k); int fw = value(k.rgb[0]);
    kind_look(MOB_FOX, 128, 13 << 4 | 4, SUMMER, false, &k); int fs = value(k.rgb[0]);
    kind_look(MOB_BOAR, 128, 13 << 4 | 12, WINTER, false, &k); int bw = value(k.rgb[0]);
    printf("winter: a cold land's fox %d in winter, %d in summer; its rooter %d in winter\n", fw, fs, bw);
    CHECK(fw > 220 && fs < 200 && bw < 200, "a fox white in a cold winter, a rooter never (%d, %d, %d)", fw, fs, bw);

    /* ---------- belly, shadow ---------- */
    int flat = 0, warm = 0;
    for (int t = 0; t < NT; t++) for (int h = 0; h < 256; h += 7) for (int s = 0; s < 4; s++) {
        kind_look(types[t], 100, h, s, false, &k);
        flat += value(k.rgb[1]) <= value(k.rgb[0]);
        float lbr = (k.rgb[0][2] + 1.0f) / (k.rgb[0][0] + 1.0f), sbr = (k.rgb[5][2] + 1.0f) / (k.rgb[5][0] + 1.0f);
        warm += !(sbr > lbr && value(k.rgb[5]) < value(k.rgb[0]));
    }
    printf("belly: %d coats with a belly no lighter than the back, %d shadows not cooler and darker\n", flat, warm);
    CHECK(flat == 0, "a light belly (%d)", flat);
    CHECK(warm == 0, "a cool, dark shadow side (%d)", warm);

    /* ---------- eyes ---------- */
    int front = 0;
    for (int t = 0; t < KP_PURSUER; t++) for (int g = 0; g < 256; g += 15) {
        kind_look(pl_type[t], g, pl_home[t], SUMMER, false, &k);
        kind_paint(pl_type[t], g, pl_home[t], false, 0, px);
        for (int i = 0; i < k.w * k.h; i++) if (px[i] == 3) front += i % k.w == k.w - 1;
    }
    printf("eyes: %d grazers with the eye at the front of the head\n", front);
    CHECK(front == 0, "a grazer's eyes to the side (%d)", front);

    /* ---------- pet ---------- */
    int ph = kind_typical(MOB_BOAR);
    kind_look(MOB_BOAR, 160, ph, SUMMER, true, &k);
    kind_paint(MOB_BOAR, 160, ph, true, 0, px); int pb = count(px, k.w * k.h, 2);
    kind_paint(MOB_BOAR, 160, ph, false, 0, px); int wb = count(px, k.w * k.h, 2);
    CHECK(kind_plan(MOB_BUNNY, kind_typical(MOB_BUNNY)) == KP_HOPPER && kind_plan(MOB_BOAR, ph) == KP_ROOTER && kind_plan(MOB_FOX, kind_typical(MOB_FOX)) == KP_PURSUER,
          "the album's and a pet's: a bunny, a boar, a fox");
    printf("pet: %d light texels on a pet, %d on a wild one\n", pb, wb);
    CHECK(pb > wb + 2, "a pet's patches (%d, %d)", pb, wb);

    /* ---------- variety, and the sheet: hoppers then rooters, cold down, wet across; summer left, winter right ---------- */
    uint32_t seen[864]; int ns = 0;
    memset(sheet, 40, sizeof sheet);
    for (int ci = 0; ci < 6; ci++) for (int wi = 0; wi < 6; wi++) for (int t = 0; t < NT; t++) for (int g = 0; g < 8; g++) {
        int c = ci * 3, w = wi * 3, h = c << 4 | w;
        int gene = (t == 1 ? 60 : 20) + c * 11 + g * 3;               /* the cold's are bigger (the model's traits) */
        kind_look(types[t], gene, h, SUMMER, false, &k);
        kind_paint(types[t], gene, h, false, 0, px);
        uint32_t x = 2166136261u;
        for (int i = 0; i < k.w * k.h; i++) x = (x ^ px[i]) * 16777619u;
        for (int i = 0; i < 18; i++) x = (x ^ k.rgb[i / 3][i % 3]) * 16777619u;
        int j = 0; while (j < ns && seen[j] != x) j++;
        if (j == ns && ns < 864) seen[ns++] = x;
        if (g == 4) for (int s = 0; s < 2; s++) {
            kind_look(types[t], gene, h, s ? WINTER : SUMMER, false, &k);
            put(s * 6 * CW + wi * CW + 4, (t * 6 + ci) * CH + 4, &k, px);
        }
    }
    printf("variety: %d looks over 36 lands x 3 kinds x 8 genes\n", ns);
    CHECK(ns >= 150, "many looks (%d)", ns);

    /* ---------- plans: from the land, all of them in a world ---------- */
    int share[KP_N] = {0}, nl = 0, one = 0;
    for (int z = -6144; z < 6144; z += 64) for (int x = -6144; x < 6144; x += 64) {
        int h = kind_home(x, z); nl++;
        for (int t = 0; t < NT; t++) share[kind_plan(types[t], h)]++;
    }
    for (int h = 0; h < 256; h++) one += kind_plan(MOB_BUNNY, h) == kind_plan(MOB_BOAR, h);
    printf("plans: of the land's grazers and hunters");
    for (int p = 0; p < KP_N; p++) printf(" %s %.0f%%", kind_plan_name[p], 100.0 * share[p] / nl);
    printf("\n");
    for (int p = 0; p < KP_N; p++) CHECK(share[p] * 100 >= nl * 3, "%s comes up (%.1f%% of its role's land)", kind_plan_name[p], 100.0 * share[p] / nl);
    CHECK(one == 0, "a land's two grazers are two plans (%d lands one)", one);

    enum { T_B = 2, T_D = 4 };                                 /* kinds.c's texels: belly (and bone), dark */
    /* ---------- big ones at the world's 8 texels a block; antlers by season; horns by mass; a cat's coat by cover ---------- */
    {
        int dens = 0, nd = 0;                                  /* each big one as many texels long as it is blocks x 8 */
        for (int p = KP_RUNNER; p < KP_N; p++) for (int g = 0; g < 256; g += 5) for (int h = 0; h < 256; h += 17) if (kind_body(pl_type[p], g, h) == p) {
            float bw, bh; kind_size(pl_type[p], g, h, &bw, &bh); kind_look(pl_type[p], g, h, SUMMER, false, &k);
            if (bw * 8.0f > (float)(k.w + 1) && k.w < KIND_W) { if (!dens) printf("  %s gene %d: %d texels for %.2f blocks\n", kind_plan_name[p], g, k.w, bw); dens++; }
            nd += bw * 8.0f > (float)(k.w - 1);
        }
        CHECK(dens == 0 && nd > 100, "big ones: as many texels long as blocks x 8, or the most (%d not; %d at the world's density)", dens, nd);
        int bt = pl_type[KP_BROWSER], bh0 = pl_home[KP_BROWSER], rows[5], tines[5], doe[5];
        static const float fy[5] = {0.02f, 0.15f, 0.30f, 0.60f, 0.95f};   /* March (cast), May, July (velvet), October, February (hard) */
        int stag = like(bt, 201, bh0, bh0, KP_BROWSER) | 1;
        M.start = SPRING + 1; M.tod = 0; S.seasons = SEASONS_NORTH;
        for (int i = 0; i < 5; i++) {
            M.day = (int)(fy[i] * YEAR_D) + 1;
            kind_look(bt, stag, bh0, SUMMER, false, &k); kind_paint(bt, stag, bh0, false, 0, px);
            rows[i] = k.h; tines[i] = 0;
            for (int n = 0; n < k.w * k.h; n++) tines[i] += px[n] == T_B && n / k.w < k.h / 2;   /* bone up over the back */
            kind_look(bt, stag & ~1, bh0, SUMMER, false, &k); doe[i] = k.h;
        }
        printf("antlers: rows %d %d %d %d %d (March .. February), bone %d %d %d %d %d, a doe %d high all year\n", rows[0], rows[1], rows[2], rows[3], rows[4], tines[0], tines[1], tines[2], tines[3], tines[4], doe[0]);
        CHECK(rows[0] < rows[1] && rows[1] <= rows[2] && rows[2] <= rows[3] && rows[3] == rows[4], "antlers: cast in March, grown through the summer (BDS)");
        CHECK(tines[1] == 0 && tines[2] == 0 && tines[3] > 0 && tines[4] > 0, "antlers: in velvet (the coat's colour) until August, bone after");
        CHECK(doe[0] == doe[3] && doe[0] == rows[0], "antlers: a doe has none");
        int small = like(bt, 140, bh0, bh0, KP_BROWSER) | 1;
        M.day = (int)(0.6f * YEAR_D) + 1;
        kind_look(bt, small, bh0, SUMMER, false, &k); int hs = k.h; kind_look(bt, small & ~1, bh0, SUMMER, false, &k); hs -= k.h;
        kind_look(bt, stag, bh0, SUMMER, false, &k); int hb = k.h; kind_look(bt, stag & ~1, bh0, SUMMER, false, &k); hb -= k.h;
        CHECK(hb > hs, "antlers: bigger the bigger the deer (Grabowski & Hansen 2024: %d rows at %.0f kg, %d at %.0f kg)", hs, kind_kg(small), hb, kind_kg(stag));
        S.seasons = SEASONS_OFF; kind_look(bt, stag, bh0, SUMMER, false, &k);
        CHECK(k.h == rows[3], "antlers: with the seasons off, hard all year");
        M.start = SPRING + 1; M.day = (int)(0.6f * YEAR_D) + 1; S.seasons = SEASONS_NORTH;   /* the rest in October: the stags in hard antler */
        int rt = pl_type[KP_RUNNER], rh = pl_home[KP_RUNNER], hn[2];
        for (int i = 0; i < 2; i++) {                          /* the horns: dark texels over the body, not the hooves or the muzzle */
            int g = like(rt, i ? 255 : 60, rh, rh, KP_RUNNER);
            kind_look(rt, g, rh, SUMMER, false, &k); kind_paint(rt, g, rh, false, 0, px);
            hn[i] = -1; for (int n = 0; n < k.w * (k.h - 1); n++) hn[i] += px[n] == T_D;
        }
        CHECK(hn[1] > hn[0], "horns: longer the bigger (%d texels, %d)", hn[0], hn[1]);
        int st = pl_type[KP_STALKER], lo = 130, hi = 255, mk[2] = {0, 0};
        for (int i = 0; i < 2; i++) {                          /* the coat: the least stalking cat's against the most's (a trait set through the home's high byte) */
            int h = ((i ? hi : lo) + 1) << 8 | (pl_home[KP_STALKER] & 255);
            kind_look(st, 128, h, SUMMER, false, &k); kind_paint(st, 128, h, false, 0, px);
            for (int y = 0; y < k.h - 2; y++) for (int x = 3; x < k.w - 3; x++) mk[i] += px[y * k.w + x] == T_D;
        }
        int mlo = mk[0], mhi = mk[1];
        CHECK(mlo == 0 && mhi > 0, "a cat's coat: plain in the open, marked in cover (Allen et al. 2011: %d marks at trait %d, %d at %d)", mlo, lo, mhi, hi);
    }

    /* ---------- readable: outlines at true size, bottom-left as on screen ---------- */
    int nm = 0, bad1 = 0, bad4 = 0, lone = 0, hole = 0, d2 = 99, d2a = 0, d2b = 0, cut = 99;
    for (int p = 0; p < KP_N; p++) for (int h = 0; h < 256; h++) for (int g = 0; g < 256; g += 32) if (kind_body(pl_type[p], g, h) == p) for (int f = 0; f < 4; f++) {
        kind_look(pl_type[p], g, h, SUMMER, false, &k);
        kind_paint(pl_type[p], g, h, false, f, px);
        uint8_t m[KIND_H][KIND_W]; memset(m, 0, sizeof m);
        for (int y = 0; y < k.h; y++) for (int x = 0; x < k.w; x++) m[KIND_H - k.h + y][x] = px[y * k.w + x] != 0;
        for (int y = 0; y < KIND_H; y++) for (int x = 0; x < KIND_W; x++) {
            int nb = (y > 0 && m[y - 1][x]) + (y < KIND_H - 1 && m[y + 1][x]) + (x > 0 && m[y][x - 1]) + (x < KIND_W - 1 && m[y][x + 1]), n8 = nb;
            for (int j = -1; j <= 1; j += 2) for (int i = -1; i <= 1; i += 2) n8 += y + j >= 0 && y + j < KIND_H && x + i >= 0 && x + i < KIND_W && m[y + j][x + i];
            if ((m[y][x] && !n8) || (!m[y][x] && nb == 4)) { static bool once[KP_N]; if (!once[p]) { once[p] = true; char t[48]; snprintf(t, sizeof t, "a %s, frame %d: lone or hole at %d,%d", kind_plan_name[p], f, x, y); show(t, m); } }
            lone += m[y][x] && !n8; hole += !m[y][x] && nb == 4;   /* lone: touching nothing, a corner too */
        }
        if (f == 1 || f == 2) { memcpy(fm[nf], m, sizeof m); fplan[nf++] = (uint8_t)p; continue; }
        if (f) continue;
        memcpy(am[na], m, sizeof m); aplan[na++] = (uint8_t)p;
        int j = 0; while (j < nm && memcmp(mm[j], m, sizeof m)) j++;
        if (j == nm && nm < NMASK) { memcpy(mm[nm], m, sizeof m); mplan[nm++] = (uint8_t)p; }
    }
    static uint8_t proto[KP_N][NPROTO][KIND_H][KIND_W];         /* each plan seen at five sizes; mild and cold; and its land's other kind: what a player has learned */
    for (int p = 0; p < KP_N; p++) for (int q = 0; q < NPROTO; q++) {
        int h = q < NSIZE || q >= 2 * NSIZE ? pl_home[p] : (pl_home[p] & 15) | 13 << 4, g = (q % NSIZE) * 255 / (NSIZE - 1);
        if (kind_plan(pl_type[p], h) != p) h = pl_home[p];
        g = like(pl_type[p], g, h, h, p);
        if (q >= 2 * NSIZE) {                                          /* the same land's one of a trait 24 or more off */
            int a0 = kind_trait(pl_type[p], g, h);
            for (int d = 1; d < 256; d++) for (int sg = -1; sg <= 1; sg += 2) {
                int g2 = g + sg * d;
                if (g2 >= 0 && g2 < 256 && kind_body(pl_type[p], g2, h) == p && (kind_trait(pl_type[p], g2, h) - a0) * (kind_trait(pl_type[p], g2, h) - a0) >= 576) { g = g2; d = 256; break; }
            }
        }
        kind_look(pl_type[p], g, h, SUMMER, false, &k); kind_paint(pl_type[p], g, h, false, 0, px);
        memset(proto[p][q], 0, sizeof proto[p][q]);
        for (int y = 0; y < k.h; y++) for (int x = 0; x < k.w; x++) proto[p][q][KIND_H - k.h + y][x] = px[y * k.w + x] != 0;
    }
    for (int i = 0; i < nm; i++) {
        int best = 99, bp = -1;
        (void)best; (void)bp;
        for (int j = 0; j < nm; j++) if (j != i && mplan[i] != mplan[j]) {
            int d = mdist(mm[i], mm[j], 0);
            if (d < d2) { d2 = d; d2a = i; d2b = j; }
            int c = mdist(mm[i], mm[j], KIND_H - 4); if (c < cut) cut = c;
        }
    }
    for (int i = 0; i < na; i++) {
        int best = 99, bp = -1;
        for (int p = 0; p < KP_N * NPROTO; p++) { int d = mdist(am[i], proto[p / NPROTO][p % NPROTO], 0); if (d < best || (d == best && p / NPROTO == aplan[i])) { best = d; bp = p / NPROTO; } }
        bad1 += bp != aplan[i];
        if (bp != aplan[i]) { static bool once[KP_N]; if (!once[aplan[i]]) { once[aplan[i]] = true; char t[48]; snprintf(t, sizeof t, "a %s read as a %s", kind_plan_name[aplan[i]], kind_plan_name[bp]); show(t, am[i]); } }
    }
    for (int i = 0; i < nf; i++) {
        int best = 99, bp = -1;
        for (int p = 0; p < KP_N * NPROTO; p++) { int d = mdist(fm[i], proto[p / NPROTO][p % NPROTO], 0); if (d < best || (d == best && p / NPROTO == fplan[i])) { best = d; bp = p / NPROTO; } }
        bad4 += bp != fplan[i];
        if (bp != fplan[i]) { static bool once[KP_N]; if (!once[fplan[i]]) { once[fplan[i]] = true; char t[48]; snprintf(t, sizeof t, "a %s's step read as a %s", kind_plan_name[fplan[i]], kind_plan_name[bp]); show(t, fm[i]); } }
    }
    if (d2 < 8) { show("the nearest two of different plans:", mm[d2a]); show("and", mm[d2b]); }
    { int mx[KP_N][KP_N]; for (int a = 0; a < KP_N; a++) for (int b = 0; b < KP_N; b++) mx[a][b] = 99;
      for (int i = 0; i < nm; i++) for (int j = 0; j < nm; j++) if (i != j) { int d = mdist(mm[i], mm[j], 0); if (d < mx[mplan[i]][mplan[j]]) mx[mplan[i]][mplan[j]] = d; }
      printf("readable: nearest outlines, texels apart (the diagonal: two of one plan)\n");
      for (int a = 0; a < KP_N; a++) { printf("  %-8s", kind_plan_name[a]); for (int b = 0; b < KP_N; b++) printf(" %3d", mx[a][b]); printf("\n"); } }
    printf("readable: %d outlines; nearest two of different plans %d texels apart (%s, %s); %d of %d met nearer another plan's typical ones than their own's; %d steps so; %d lone texels, %d holes; cut to the bottom 4 rows, %d apart\n",
           nm, d2, kind_plan_name[mplan[d2a]], kind_plan_name[mplan[d2b]], bad1, na, bad4, lone, hole, cut);
    CHECK(d2 >= 8, "R2: two plans' outlines differ by 8 texels or more (%d: %s, %s)", d2, kind_plan_name[mplan[d2a]], kind_plan_name[mplan[d2b]]);
    CHECK(bad1 * 100 <= na, "R1: each one met nearest its own plan's typical ones (%d of %d not)", bad1, na);
    CHECK(bad4 * 100 <= nf, "R4: a step's frames nearest their own plan's typical one (%d of %d not)", bad4, nf);
    CHECK(lone == 0 && hole == 0, "R6: no lone texel, no hole (%d, %d)", lone, hole);
    CHECK(cut < 8, "control: cut to the bottom 4 rows, R2 fails (%d)", cut);
    if (argc > 1) {
        FILE *f = fopen(argv[1], "wb");
        if (f) { fprintf(f, "P6\n%d %d\n255\n", 12 * CW, NT * 6 * CH); for (int y = 0; y < NT * 6 * CH; y++) fwrite(sheet[y], 3, 12 * CW, f); fclose(f); }
    }
    if (argc > 3) {                                            /* lands: six lands' wild ones, each a row of a role, twelve genes across */
        static const int lh[6] = {2 << 4 | 2, 3 << 4 | 12, 7 << 4 | 6, 7 << 4 | 12, 11 << 4 | 4, 13 << 4 | 10};
        memset(sheet, 40, sizeof sheet);
        for (int l = 0; l < 6; l++) for (int t = 0; t < NT; t++) for (int i = 0; i < 12; i++) {
            int g = (t == 1 ? 120 : t == 2 ? 40 : 10) + i * (t == 1 ? 11 : 13);
            kind_look(types[t], g, lh[l], SUMMER, false, &k); kind_paint(types[t], g, lh[l], false, 0, px);
            put(i * CW + 4, (l * NT + t) * CH + 4, &k, px);
        }
        FILE *f = fopen(argv[3], "wb");
        if (f) { fprintf(f, "P6\n%d %d\n255\n", 12 * CW, NT * 6 * CH); for (int y = 0; y < NT * 6 * CH; y++) fwrite(sheet[y], 3, 12 * CW, f); fclose(f); }
    }
    if (argc > 2) {                                            /* the plans: a row each, gene across, mild left (deer: stags), cold right; */
        static uint8_t ps[(KP_N + 1) * CH][12 * CW][3];        /* the last row a big stag March to February, and cats from the open to cover */
        memset(ps, 40, sizeof ps);
        for (int p = 0; p < KP_N; p++) for (int c = 0; c < 2; c++) for (int g = 0; g < 6; g++) {
            int h = c ? (pl_home[p] & 15) | (p == KP_DIGGER ? 14 : 12) << 4 : pl_home[p];
            if (kind_plan(pl_type[p], h) != p) h = pl_home[p];
            int gg = like(pl_type[p], g * 51, h, h, p);
            if (p == KP_BROWSER) gg = c ? gg & ~1 : gg | 1;
            kind_look(pl_type[p], gg, h, SUMMER, false, &k);
            kind_paint(pl_type[p], gg, h, false, 0, px);
            memset(sheet, 40, sizeof sheet); put(0, 0, &k, px);
            for (int y = 0; y < CH - 8; y++) memcpy(ps[p * CH + 4 + y][(c * 6 + g) * CW + 4], sheet[y][0], (size_t)(CW - 8) * 3);
        }
        int d0 = M.day;
        for (int i = 0; i < 12; i++) {
            int t = i < 6 ? pl_type[KP_BROWSER] : pl_type[KP_STALKER], g = i < 6 ? like(t, 230, pl_home[KP_BROWSER], pl_home[KP_BROWSER], KP_BROWSER) | 1 : 200;
            int h = i < 6 ? pl_home[KP_BROWSER] : (130 + (i - 6) * 25 + 1) << 8 | (pl_home[KP_STALKER] & 255);
            if (i < 6) M.day = i * YEAR_D / 6 + 1;
            kind_look(t, g, h, SUMMER, false, &k); kind_paint(t, g, h, false, 0, px);
            memset(sheet, 40, sizeof sheet); put(0, 0, &k, px);
            for (int y = 0; y < CH - 8; y++) memcpy(ps[KP_N * CH + 4 + y][i * CW + 4], sheet[y][0], (size_t)(CW - 8) * 3);
        }
        M.day = d0;
        FILE *f = fopen(argv[2], "wb");
        if (f) { fprintf(f, "P6\n%d %d\n255\n", 12 * CW, (KP_N + 1) * CH); for (int y = 0; y < (KP_N + 1) * CH; y++) fwrite(ps[y], 3, 12 * CW, f); fclose(f); }
    }

    /* ---------- voice ---------- */
    static const int call_id[NT] = {SFX_SQUEAK, SFX_OINK, SFX_YIP};
    S.sound = 1; audio_spy = spy;
    for (int t = 0; t < NT; t++) {
        int th = kind_typical(types[t]);
        int o, small = kind_voice(types[t], 0, th, false, &o), big = kind_voice(types[t], 255, th, false, &o);
        int young = kind_voice(types[t], 128, th, true, &o), grown = kind_voice(types[t], 128, th, false, &o);
        int ow, od, wet = kind_voice(types[t], 128, 7 << 4 | 15, false, &ow), dry = kind_voice(types[t], 128, 7 << 4 | 0, false, &od);
        double lf[2], rough[2];
        for (int k = 0; k < 2; k++) {                                  /* the sound: a big one in a forest, a small one on open ground */
            int n = 0, r = 0; double f = 0;
            for (int rep = 0; rep < 20; rep++) {
                audio_init(); spy_n = spy_rough = 0; spy_lf = 0;
                sfx_voice(call_id[t], k ? 12 : -3, k ? 15 : 0, P.x, P.y + 1.0f, P.z);
                n += spy_n; r += spy_rough; f += spy_lf;
            }
            lf[k] = n ? f / n : 0; rough[k] = n ? (double)r / n : 0;
        }
        printf("voice: %s small %+d big %+d, young %+d grown %+d, dry %+d (open %d) wet %+d (open %d); sound %.2f to %.2f octaves, rough %.2f to %.2f\n",
               tname[t], small, big, young, grown, dry, od, wet, ow, lf[0], lf[1], rough[0], rough[1]);
        CHECK(small >= big + 4, "%s: a bigger body calls lower (%+d, %+d)", tname[t], small, big);
        CHECK(young >= grown + 6, "%s: a young one calls higher (%+d, %+d)", tname[t], young, grown);
        CHECK(dry >= wet + 2 && od > ow, "%s: lower where wet and closed (%+d, %+d; open %d, %d)", tname[t], dry, wet, od, ow);
        CHECK(lf[1] > lf[0] + 1.0, "%s: the sound's pitch follows (%.2f, %.2f)", tname[t], lf[0], lf[1]);
        CHECK(rough[1] > rough[0] + 0.2, "%s: rougher in the open (%.2f, %.2f)", tname[t], rough[0], rough[1]);
    }
    audio_spy = NULL;
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
