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
 *   pet      a pet's coat has white patches; a wild one's none
 *   variety  the lands make many looks: over 36 lands x 3 kinds x 8 genes, at least 150 differ
 *   voice    a call is lower the bigger the body (the smallest gene's 4 semitones over the biggest's), higher the
 *            young (6); lower where wet and closed than where dry and open (2); through the sound itself: its voices'
 *            pitch follows, and more of them are rough (noise, pulses) in the open than in a forest
 *
 * usage: build/kinds [sheet.ppm]   (exit status 1 on a failure; with a path, a picture of the kinds by land)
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
        bad += k.w > KIND_W || k.h > KIND_H || fabsf(bw * 8 - k.w) > 0.01f || fabsf(bh * 8 - k.h) > 0.01f || k.legs < 1;
        kind_paint(types[t], g, h, false, 0, px);
        for (int f = 1; f <= 3; f++) { kind_paint(types[t], g, h, false, f, p2); still += !memcmp(px, p2, (size_t)(k.w * k.h)); }
    }
    printf("texels: %d bodies off the grid or too big, %d frames the same as the still one\n", bad, still);
    CHECK(bad == 0, "8 texels a block, within %dx%d (%d)", KIND_W, KIND_H, bad);
    CHECK(still == 0, "a step and a blink each change it (%d the same)", still);

    /* ---------- bergmann ---------- */
    for (int t = 0; t < NT; t++) {
        int down = 0; float a0 = 0, a1 = 0, prev = 0;
        for (int g = 0; g < 256; g++) {
            float bw, bh;
            kind_size(types[t], g, KIND_TYPICAL_HOME, &bw, &bh);
            float a = bw * bh;
            if (g && a < prev) down++;
            if (!g) a0 = a;
            a1 = prev = a;
        }
        printf("bergmann: a %s %.2f to %.2f square blocks from gene 0 to 255\n", tname[t], a0, a1);
        CHECK(down == 0 && a1 > a0 * 1.5f, "%s: bigger with its gene (%d steps down, %.2f to %.2f)", tname[t], down, a0, a1);
    }

    /* ---------- allen ---------- */
    kind_paint(MOB_BUNNY, 128, 2 << 4 | 8, false, 0, px); kind_look(MOB_BUNNY, 128, 2 << 4 | 8, SUMMER, false, &k);
    int ear_w = 0; for (int y = 0; y < k.h && !px[y * k.w + 1]; y++) ear_w++;   /* rows above the body (its rump's column) */
    kind_paint(MOB_BUNNY, 128, 13 << 4 | 8, false, 0, px); kind_look(MOB_BUNNY, 128, 13 << 4 | 8, SUMMER, false, &k);
    int ear_c = 0; for (int y = 0; y < k.h && !px[y * k.w + 1]; y++) ear_c++;
    kind_look(MOB_BOAR, 200, 2 << 4 | 8, SUMMER, false, &k); int leg_w = k.legs;
    kind_look(MOB_BOAR, 200, 13 << 4 | 8, SUMMER, false, &k); int leg_c = k.legs;
    printf("allen: a hopper's ears %d rows warm, %d cold; a rooter's legs %d warm, %d cold\n", ear_w, ear_c, leg_w, leg_c);
    CHECK(ear_w > ear_c, "ears shorter in the cold (%d, %d)", ear_w, ear_c);
    CHECK(leg_w > leg_c, "legs shorter in the cold (%d, %d)", leg_w, leg_c);
    int fe[2], fl[2], ft[2];
    for (int c = 0; c < 2; c++) {                              /* a fox: ears above the head's top, legs, the brush's texels */
        int h = (c ? 13 : 2) << 4 | 8;
        kind_look(MOB_FOX, 200, h, SUMMER, false, &k); kind_paint(MOB_FOX, 200, h, false, 0, px);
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

    /* ---------- gloger, ground ---------- */
    for (int t = 0; t < NT; t++) {
        kind_look(types[t], 128, 6 << 4 | 1, SUMMER, false, &k); int dry = value(k.rgb[0]), sand_d = dist2(k.rgb[0], 206, 178, 128);
        kind_look(types[t], 128, 6 << 4 | 14, SUMMER, false, &k); int wet = value(k.rgb[0]), sand_w = dist2(k.rgb[0], 206, 178, 128);
        printf("gloger: a %s's coat value %d dry, %d wet\n", tname[t], dry, wet);
        CHECK(wet + 20 < dry, "%s: darker where wet (%d, %d)", tname[t], wet, dry);
        CHECK(sand_d < sand_w, "%s: a dry land's coat nearer sand (%d, %d)", tname[t], sand_d, sand_w);
    }

    /* ---------- winter ---------- */
    kind_look(MOB_BUNNY, 128, 13 << 4 | 8, WINTER, false, &k); int cw = value(k.rgb[0]);
    kind_look(MOB_BUNNY, 128, 13 << 4 | 8, SUMMER, false, &k); int cs = value(k.rgb[0]);
    kind_look(MOB_BUNNY, 128, 3 << 4 | 8, WINTER, false, &k); int ww = value(k.rgb[0]);
    printf("winter: a cold land's hopper %d in winter, %d in summer; a warm land's %d in winter\n", cw, cs, ww);
    CHECK(cw > 220 && cs < 200 && ww < 200, "white in a cold winter only (%d, %d, %d)", cw, cs, ww);
    kind_look(MOB_FOX, 128, 13 << 4 | 8, WINTER, false, &k); int fw = value(k.rgb[0]);
    kind_look(MOB_FOX, 128, 13 << 4 | 8, SUMMER, false, &k); int fs = value(k.rgb[0]);
    kind_look(MOB_BOAR, 128, 13 << 4 | 8, WINTER, false, &k); int bw = value(k.rgb[0]);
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
    for (int t = 0; t < 2; t++) for (int g = 0; g < 256; g += 15) {
        kind_look(types[t], g, KIND_TYPICAL_HOME, SUMMER, false, &k);
        kind_paint(types[t], g, KIND_TYPICAL_HOME, false, 0, px);
        for (int i = 0; i < k.w * k.h; i++) if (px[i] == 3) front += i % k.w == k.w - 1;
    }
    printf("eyes: %d grazers with the eye at the front of the head\n", front);
    CHECK(front == 0, "a grazer's eyes to the side (%d)", front);

    /* ---------- pet ---------- */
    kind_look(MOB_BOAR, 160, KIND_TYPICAL_HOME, SUMMER, true, &k);
    kind_paint(MOB_BOAR, 160, KIND_TYPICAL_HOME, true, 0, px); int pb = count(px, k.w * k.h, 2);
    kind_paint(MOB_BOAR, 160, KIND_TYPICAL_HOME, false, 0, px); int wb = count(px, k.w * k.h, 2);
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

    /* ---------- voice ---------- */
    static const int call_id[NT] = {SFX_SQUEAK, SFX_OINK, SFX_YIP};
    S.sound = 1; audio_spy = spy;
    for (int t = 0; t < NT; t++) {
        int o, small = kind_voice(types[t], 0, KIND_TYPICAL_HOME, false, &o), big = kind_voice(types[t], 255, KIND_TYPICAL_HOME, false, &o);
        int young = kind_voice(types[t], 128, KIND_TYPICAL_HOME, true, &o), grown = kind_voice(types[t], 128, KIND_TYPICAL_HOME, false, &o);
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
    if (argc > 1) {
        FILE *f = fopen(argv[1], "wb");
        if (f) { fprintf(f, "P6\n%d %d\n255\n", 12 * CW, NT * 6 * CH); for (int y = 0; y < NT * 6 * CH; y++) fwrite(sheet[y], 3, 12 * CW, f); fclose(f); }
    }
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
