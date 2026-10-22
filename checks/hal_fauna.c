/*
 * hal_fauna.c - wild ones made by their land (eco.c, kinds.c): no fixed species. A cell's grazers and hunters are body
 * masses the model evolved there (build/eco); what a wild one is and does follows from its mass and its land.
 *
 *   world    over a world's lands: the grazers are bigger in the cold (Bergmann) and in dry, open land (Jarman-Bell);
 *            they run from 0.1 kg to over 50 kg, the hunters from under 2 kg to over 21 kg; every body plan and every
 *            hunter's name (WEASEL, FOX, WILDCAT, WOLF, BIG CAT) comes up; at least 12 kinds (plan by mass decade)
 *   heads    the smaller of a cell's two kinds is met more often than its biomass share (n / M, Damuth)
 *   speed    a running animal's top speed by mass (Hirt 2017): rises from 1 kg to 60 kg, falls again by 500 kg
 *   wary     a bigger grazer runs from you further off and for longer, and takes more blows (M^1/4)
 *   prey     a 5 kg hunter takes a 2 kg grazer, not a 4 kg one, but its young; a 40 kg one takes a 60 kg grazer
 *   size     nose to tail as M^1/3: a 1.5 kg hare 0.4 blocks, a 100 kg deer 1.6
 *   herds    a big grazer of dry open land keeps in a herd of 3 or more, of a wet wood alone; a small one alone
 *   birds    no fixed species (kinds.c bird_body): within a way of life heavier in the cold (r > 0.5); more pointed
 *            wings in open land than in a wood at a like cold (+2 of 15 or more) and in the cold than the warm; darker
 *            the wetter (r < -0.5), lighter the warmer at a like wet; a robin's way 0.1-0.16 blocks long, a crow's
 *            0.3-0.45; a butterfly darker the colder (r < -0.5); a firefly's flashes 2-7 s, slower the colder
 *   life     one mass scale (life_kg): 1 mg to 500 kg, about 8% a step, every gene's mass carried over within half a
 *            step; over it lifespan ~ M^0.25 (R2) and density ~ M^-0.58 (R3), fitted slopes within 10%; a cold-blooded
 *            one's pace a Q10 of 2-3; a mouse out at night, a deer at dusk, a frog resting under 13 C; a 6 kg fox's
 *            prey window 0.01-2 kg, wider apart in water, a pack's reaching its own size
 *
 * usage: build/fauna [DIR]   (exit status 1 on a failure; DIR: lineup.ppm, wild ones of 0.5 to 100 kg side by side;
 *        birds0..2a/b.ppm, the eight ways of life sitting, and four passing over, in a cold, a middling and a warm wet land)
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
uint32_t hal_time_us(void) { return 0; }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int gene_of_kg(float kg) { return (int)lroundf(255.0f * log10f(kg / 0.1f) / 3.7f); }

static double corr(const double *s)                    /* s: n, x, y, xy, xx, yy */
{
    double n = s[0];
    return (n * s[3] - s[1] * s[2]) / sqrt((n * s[4] - s[1] * s[1]) * (n * s[5] - s[2] * s[2]) + 1e-12);
}

static void ppm(const char *path, const uint16_t *fb)
{
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = fb[i];
        unsigned char rgb[3] = {(unsigned char)((c >> 11 & 31) * 255 / 31), (unsigned char)((c >> 5 & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void lineup(const char *dir)                 /* grazers of 0.5, 3, 15, 60 and 100 kg of a dry land, hunters of 1.5, 6, 40 kg, on a field */
{
    int sx = ffloor(P.x), sz = ffloor(P.z), gy = colh_at(sx, sz);
    for (int dz = -12; dz <= 12; dz++) for (int dx = -4; dx <= 20; dx++) {
        set_block(sx + dx, gy - 1, sz + dz, GRASS);
        for (int y = gy; y < gy + 12 && y < WH; y++) set_block(sx + dx, y, sz + dz, AIR);
    }
    P.x = (float)sx + 0.5f; P.z = (float)sz + 0.5f; P.y = (float)gy; P.yaw = 0.0f; P.pitch = -0.15f;
    M.tod = LK_DAY_LEN / 3;
    for (int i = 0; i < 30; i++) { input_t in = {0}; runner_step(in); }
    mobs_clear();
    static const float kg[8] = {0.5f, 3, 15, 60, 100, 1.5f, 6, 40};
    for (int i = 0; i < 8; i++) {
        mob_t *m = &mobs[i];
        memset(m, 0, sizeof *m);
        m->gene = (uint8_t)gene_of_kg(kg[i]); m->home = 7 << 4 | 3;
        m->type = (uint8_t)(i < 5 ? kind_type(m->gene) : MOB_FOX); m->hp = 10;
        m->x = (float)sx + 4.5f + (i < 5 ? 0.0f : 2.5f); m->z = (float)sz + 0.5f + (float)(i < 5 ? i : i - 5) * 1.6f - 3.2f; m->y = (float)gy;
        m->mx = 0; m->mz = 1; m->fed = 200;
    }
    static uint16_t fb[SCREEN_W * SCREEN_H];
    game_render_full(fb);
    char path[256];
    snprintf(path, sizeof path, "%s/lineup.ppm", dir);
    ppm(path, fb);
    /* birds: the eight ways of life in three lands, sitting in a row 3 blocks off, and four passing over */
    static const int lands[3][2] = {{0, -5000}, {0, 0}, {3000, 3000}};
    for (int l = 0; l < 3; l++) {
        int bx = lands[l][0], bz = lands[l][1];
        for (int t = 0; t < 4000; t += 97) {                         /* the coldest, the middling and the warm wet land near */
            int x = bx + (t % 13) * 37, z = bz + t / 13 * 41, h = kind_home(x, z), c = h >> 4, w = h & 15;
            if ((l == 0 && c >= 12) || (l == 1 && c >= 6 && c <= 9) || (l == 2 && c <= 4 && w >= 9)) { bx = x; bz = z; break; }
        }
        world_load((float)bx + 0.5f, (float)bz + 0.5f);
        int gy = colh_at(bx, bz);
        for (int dz = -6; dz <= 6; dz++) for (int dx = -2; dx <= 10; dx++) {
            set_block(bx + dx, gy - 1, bz + dz, GRASS);
            for (int y = gy; y < gy + 10 && y < WH; y++) set_block(bx + dx, y, bz + dz, AIR);
        }
        P.x = (float)bx + 0.5f; P.z = (float)bz + 0.5f; P.y = (float)gy; P.yaw = 0.0f; P.pitch = -0.35f;
        for (int i = 0; i < 4; i++) { input_t in = {0}; runner_step(in); }   /* the camera there */
        for (int k = 0; k < 2; k++) {                                /* six slots: the first six ways, then the last two and three over */
            static const int8_t row[2][6] = {{0, 1, 2, 3, 4, 5}, {6, 7, -3, -5, -6, -1}};
            mobs_clear(); small_clear();
            for (int i = 0; i < 6; i++) {
                int s = row[k][i];
                small_put_as(bx + 3 + 2 * (i / 3), bz - 1 + i % 3 + (i / 3) * (i % 3 - 1), s < 0 ? -s : s, s < 0);
            }
            static uint16_t fb2[SCREEN_W * SCREEN_H];
            game_render_full(fb2);
            snprintf(path, sizeof path, "%s/birds%d%c.ppm", dir, l, 'a' + k);
            ppm(path, fb2);
        }
        int h = kind_home(bx, bz);
        printf("birds%d.ppm: cold %d, wet %d, trees %d\n", l, h >> 4, h & 15, tree_share(bx, bz));
    }
}

int main(int argc, char **argv)
{
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_CREATIVE);

    /* ---------- world ---------- */
    static const char *const hnames[5] = {"WEASEL", "FOX", "WILDCAT", "WOLF", "BIG CAT"};
    double sc[6] = {0}, so[6] = {0};
    float glo = 1e9f, ghi = 0, hlo = 1e9f, hhi = 0;
    int plan[KP_N] = {0}, hname[5] = {0}, kinds[KP_N][5] = {{0}}, nk = 0, small_met = 0, both = 0;
    for (int z = -6144; z < 6144; z += 96) for (int x = -6144; x < 6144; x += 96) {
        int home = kind_home(x, z), c = home >> 4, open = 15 - (home & 15);
        double lm = 0;
        int n = 0, sm = 0;
        for (int k = 0; k < 16; k++) {
            int g = eco_trait(x, z, EK_GRAZER, hash4(x, z, k, 31)) & 255, t = kind_type(g);
            float kg = kind_kg(g);
            lm += log10(kg); n++;
            if (kg < glo) glo = kg; if (kg > ghi) ghi = kg;
            int p = kind_body(t, g, home), d = (int)floorf(log10f(kg) + 1);
            plan[p]++; kinds[p][d < 0 ? 0 : d > 4 ? 4 : d] = 1;
            int h = eco_trait(x, z, EK_HUNTER, hash4(x, z, k, 37)) & 255;
            float hk = kind_kg(h);
            if (hk < hlo) hlo = hk; if (hk > hhi) hhi = hk;
            const char *nm = kind_called(MOB_FOX, h, home);
            for (int i = 0; i < 5; i++) hname[i] += !strcmp(nm, hnames[i]);
            int pf = kind_body(MOB_FOX, h, home), df = (int)floorf(log10f(hk) + 1);
            plan[pf]++; kinds[pf][df < 0 ? 0 : df > 4 ? 4 : df] = 1;
            sm += (eco_trait(x, z, EK_GRAZER, hash4(x, z, k, 41)) & 256) == 0;
        }
        lm /= n;
        double cs[6] = {1, c, lm, c * lm, c * c, lm * lm}, os[6] = {1, open, lm, open * lm, open * open, lm * lm};
        if (c >= 6 && c <= 9) for (int i = 0; i < 6; i++) so[i] += os[i];   /* openness at a like cold */
        for (int i = 0; i < 6; i++) sc[i] += cs[i];
        small_met += sm; both += 16;
    }
    for (int p = 0; p < KP_N; p++) for (int d = 0; d < 5; d++) nk += kinds[p][d];
    double rc = corr(sc), ro = corr(so);
    printf("world: grazers %.2f to %.0f kg, hunters %.1f to %.0f kg; log mass against cold r = %.2f, against open land (a like cold) r = %.2f; %d kinds (plan by mass decade)\n",
           glo, ghi, hlo, hhi, rc, ro, nk);
    printf("  plans:"); for (int p = 0; p < KP_N; p++) printf(" %s %d", kind_plan_name[p], plan[p]);
    printf("; hunters:"); for (int i = 0; i < 5; i++) printf(" %s %d", hnames[i], hname[i]); printf("\n");
    CHECK(rc > 0.5, "Bergmann: bigger in the cold (r %.2f)", rc);
    CHECK(ro > 0.2, "Jarman-Bell: bigger in open land (r %.2f)", ro);
    CHECK(glo < 1.0f && ghi > 50.0f && hlo < 2.0f && hhi > 21.0f, "masses span the lands (%.2f-%.0f, %.1f-%.0f kg)", glo, ghi, hlo, hhi);
    for (int p = 0; p < KP_N; p++) CHECK(plan[p] > 0, "%s comes up", kind_plan_name[p]);
    for (int i = 0; i < 5; i++) CHECK(hname[i] > 0, "a %s comes up", hnames[i]);
    CHECK(nk >= 12, "many kinds (%d)", nk);

    /* ---------- heads ---------- */
    double small_share = (double)small_met / both;
    printf("heads: the smaller kind met %.0f%% of the time\n", 100 * small_share);
    CHECK(small_share > 0.55, "the smaller kind is met more often (%.0f%%)", 100 * small_share);

    /* ---------- speed, wary, prey, herds ---------- */
    float v1 = kind_speed(MOB_BOAR, gene_of_kg(1)), v10 = kind_speed(MOB_BOAR, gene_of_kg(10)), v60 = kind_speed(MOB_BOAR, gene_of_kg(60)), v500 = kind_speed(MOB_BOAR, gene_of_kg(500));
    printf("speed: 1 kg %.2f, 10 kg %.2f, 60 kg %.2f, 500 kg %.2f (a 30 kg one's 1)\n", v1, v10, v60, v500);
    CHECK(v1 < v10 && v10 < v60 && v500 < v60, "speed rises with mass, then falls (Hirt)");
    float w1 = kind_wary(gene_of_kg(1)), w60 = kind_wary(gene_of_kg(60));
    int f1 = kind_flee(MOB_BUNNY, gene_of_kg(1)), f60 = kind_flee(MOB_BOAR, gene_of_kg(60)), h10 = kind_hp(MOB_BOAR, gene_of_kg(10)), h100 = kind_hp(MOB_BOAR, gene_of_kg(100));
    printf("wary: 1 kg runs at %.1f blocks for %d frames, 60 kg at %.1f for %d; blows 10 kg %d, 100 kg %d\n", w1, f1, w60, f60, h10, h100);
    CHECK(w1 < w60 && f1 < f60 && h10 < h100, "a bigger one runs sooner and longer, and takes more blows");
    bool p1 = kind_takes(gene_of_kg(5), gene_of_kg(2), false), p2 = !kind_takes(gene_of_kg(5), gene_of_kg(4), false),
         p3 = kind_takes(gene_of_kg(5), gene_of_kg(4), true), p4 = kind_takes(gene_of_kg(40), gene_of_kg(60), false);
    printf("prey: 5 kg hunter takes 2 kg %d, not 4 kg %d, a 4 kg one's young %d; 40 kg takes 60 kg %d\n", p1, p2, p3, p4);
    CHECK(p1 && p2 && p3 && p4, "Carbone: a small hunter takes prey under half its mass, a big one its own size");
    int hd = kind_herd(gene_of_kg(60), 7 << 4 | 1), hw = kind_herd(gene_of_kg(60), 7 << 4 | 14), hs = kind_herd(gene_of_kg(2), 7 << 4 | 1);
    printf("herds: 60 kg on dry open land %d, in a wet wood %d; 2 kg on open land %d\n", hd, hw, hs);
    CHECK(hd >= 3 && hw == 1 && hs == 1, "Jarman: big ones of open land in herds");

    float l1, l100, bh;
    kind_size(MOB_BUNNY, gene_of_kg(1.5f), 7 << 4 | 3, &l1, &bh); kind_size(MOB_BOAR, gene_of_kg(100), 7 << 4 | 3, &l100, &bh);
    printf("size: a 1.5 kg one %.2f blocks long, a 100 kg one %.2f\n", l1, l100);
    CHECK(l1 > 0.35f && l1 < 0.5f && l100 > 1.4f && l100 < 1.9f, "as long as their mass (a hare 0.4 m, a red deer 1.6 m)");

    /* ---------- birds, butterflies, fireflies ---------- */
    {
        double bm[6] = {0}, bl[6] = {0}, fl[6] = {0}, wo = 0, ww = 0, wc = 0, wh = 0, lw = 0, lc = 0;
        int nwo = 0, nww = 0, nwc = 0, nwh = 0, nlw = 0, nlc = 0;
        for (int z = -6144; z < 6144; z += 192) for (int x = -6144; x < 6144; x += 192) {
            int home = kind_home(x, z), c = home >> 4, w = home & 15, ts = tree_share(x, z);
            for (int s = 0; s < NSONG; s++) {
                bird_t b;
                bird_body(s, x, z, (unsigned)(x ^ z), &b);
                double lm = log(b.kg), L = (b.r + b.g + b.b) / 3.0;
                if (s == SONG_SWEEP) { double v[6] = {1, c, lm, c * lm, c * c, lm * lm}; for (int i = 0; i < 6; i++) bm[i] += v[i]; }
                if (s == SONG_LARK && c >= 4 && c <= 11) { double v[6] = {1, w, L, w * L, w * w, L * L}; for (int i = 0; i < 6; i++) bl[i] += v[i]; }
                if (c >= 6 && c <= 9) { if (ts >= 24) wo += b.wing, nwo++; else if (ts <= 4) ww += b.wing, nww++; }
                if (ts <= 4) { if (c >= 11) wc += b.wing, nwc++; else if (c <= 4) wh += b.wing, nwh++; }
                if (s == SONG_LARK && w >= 5 && w <= 9) { if (c <= 4) lw += L, nlw++; else if (c >= 7 && c <= 10) lc += L, nlc++; }
            }
            uint8_t rgb[3];
            fly_rgb(0, x, z, rgb);
            double L = (rgb[0] + rgb[1] + rgb[2]) / 3.0, v[6] = {1, c, L, c * L, c * c, L * L};
            for (int i = 0; i < 6; i++) fl[i] += v[i];
        }
        double rb = corr(bm), rl = corr(bl), rf = corr(fl);
        wo /= nwo ? nwo : 1; ww /= nww ? nww : 1; wc /= nwc ? nwc : 1; wh /= nwh ? nwh : 1; lw /= nlw ? nlw : 1; lc /= nlc ? nlc : 1;
        bird_t rob, crow;
        bird_body(SONG_SWEEP, 0, 0, 1, &rob); bird_body(SONG_CROAK, 0, 0, 1, &crow);
        printf("birds: mass against cold r = %.2f; wings open %.1f, wood %.1f (a like cold), open cold %.1f, open warm %.1f; lightness against wet r = %.2f, "
               "warm %.0f, mid %.0f; a robin's way %.2f blocks, a crow's %.2f; butterflies' lightness against cold r = %.2f\n",
               rb, ww, wo, wc, wh, rl, lw, lc, rob.len, crow.len, rf);
        CHECK(rb > 0.5, "Bergmann within a way of life (r %.2f)", rb);
        CHECK(nwo && nww && ww >= wo + 2, "pointed wings in open land (%.1f against %.1f)", ww, wo);
        CHECK(nwc && nwh && wc > wh, "and in the cold (%.1f against %.1f)", wc, wh);
        CHECK(rl < -0.5, "Gloger: darker the wetter (r %.2f)", rl);
        CHECK(nlw && nlc && lw > lc, "lighter the warmer (%.0f against %.0f)", lw, lc);
        CHECK(rob.len > 0.1f && rob.len < 0.16f && crow.len > 0.3f && crow.len < 0.45f, "a robin's size and a crow's (%.2f, %.2f)", rob.len, crow.len);
        CHECK(rf < -0.5, "butterflies darker the colder (r %.2f)", rf);
        int plo = 1 << 30, phi = 0, pw = 0, pc = 0;
        M.day = SEASON_D + SEASON_D / 2;                            /* midsummer, across the lands */
        for (int z = -6144; z < 6144; z += 384) for (int x = -6144; x < 6144; x += 384) {
            int p = glow_period(x, z), t = climate_temp_now(x, z);
            if (t < T_FREEZE + 14 * DEG) continue;                  /* no fireflies under 14 C */
            if (p < plo) plo = p; if (p > phi) phi = p;
            if (t >= T_FREEZE + 19 * DEG) pw = p; else if (t < T_FREEZE + 15 * DEG) pc = p;
        }
        printf("fireflies: %d to %d frames between flashes on a summer evening (a warm land %d, a cool one %d)\n", plo, phi, pw, pc);
        CHECK(plo >= 60 && phi <= 210, "a firefly's period 2-7 s (Photinus)");
        CHECK(pw && pc && pw < pc, "faster in the warm (%d against %d)", pw, pc);
    }

    /* ---------- life: one mass scale and its rates (R2, R3, R4) ---------- */
    {
        double sl[6] = {0}, sd[6] = {0}, sc[6] = {0}, worst = 0;
        for (int m = 0; m < 256; m++) {
            double x = log10(life_kg(m)), l = log10(life_years(life_kg(m), 20, false)), d = log10(life_density(life_kg(m))),
                   c = log10(life_years(life_kg(m), 10, true));
            double vl[6] = {1, x, l, x * l, x * x, l * l}, vd[6] = {1, x, d, x * d, x * x, d * d}, vc[6] = {1, x, c, x * c, x * x, c * c};
            for (int i = 0; i < 6; i++) sl[i] += vl[i], sd[i] += vd[i], sc[i] += vc[i];
        }
        for (int g = 0; g < 256; g++) { double e = fabs(log(life_kg(life_m(kind_kg(g))) / kind_kg(g))); if (e > worst) worst = e; }
#define SLOPE(s) (((s)[0] * (s)[3] - (s)[1] * (s)[2]) / ((s)[0] * (s)[4] - (s)[1] * (s)[1]))
        double bl = SLOPE(sl), bd = SLOPE(sd), bc = SLOPE(sc), step = life_kg(129) / life_kg(128) - 1;
        double q10 = life_pace(1, 25, true) / life_pace(1, 15, true);
        printf("life: %.3g mg to %.0f kg, %.1f%% a step, genes carried within %.1f%%; lifespan ~ M^%.3f (cold-blooded %.3f), density ~ M^%.3f; Q10 %.2f\n",
               life_kg(0) * 1e6, life_kg(255), 100 * step, 100 * (exp(worst) - 1), bl, bc, bd, q10);
        CHECK(fabs(life_kg(0) * 1e6 - 1) < 0.01 && fabs(life_kg(255) - 500) < 1 && step > 0.07 && step < 0.09, "1 mg to 500 kg, about 8%% a step");
        CHECK(exp(worst) - 1 < step / 2 + 0.005, "a gene's mass carried over within half a step (%.1f%%)", 100 * (exp(worst) - 1));
        CHECK(fabs(bl / 0.25 - 1) < 0.1 && fabs(bc / 0.25 - 1) < 0.1, "R2: lifespan ~ M^0.25 within 10%% (%.3f, %.3f)", bl, bc);
        CHECK(fabs(bd / -0.58 - 1) < 0.1, "R3: density ~ M^-0.58 within 10%% (%.3f)", bd);
        CHECK(q10 > 2 && q10 < 3 && life_pace(1, 30, false) == life_pace(1, 0, false), "a cold-blooded one slows with the cold, a warm-blooded one not (Q10 %.2f)", q10);
        float ym = life_years(0.02f, 20, false), yd = life_years(100, 20, false), dd = life_density(60), dm = life_density(0.02f);
        printf("  a mouse lasts %.1f years, a deer %.0f; %.0f deer and %.0f mice to a km^2\n", ym, yd, dd, dm);
        CHECK(ym > 2 && ym < 5 && yd > 15 && yd < 35 && dd > 3 && dd < 30 && dm > 300 && dm < 3000, "a mouse's and a deer's life and numbers");
        int hm = life_hour(0.02f, 20, false), hd = life_hour(60, 20, false), hb = life_hour(300, 20, false),
            hf = life_hour(0.03f, 10, true), hw = life_hour(0.03f, 22, true), hs = life_hour(0.03f, 15, true);
        printf("  hours: mouse %d, deer %d, bison %d; a frog at 10 C %d, 15 C %d, 22 C %d (0 day, 1 dusk, 2 night, 3 rest)\n", hm, hd, hb, hf, hs, hw);
        CHECK(hm == LH_NIGHT && hd == LH_DUSK && hb == LH_DAY && hf == LH_REST && hs == LH_DAY && hw == LH_NIGHT, "when each is out");
        float lo, hi, wlo, whi, plo, phi;
        life_window(6, LM_GROUND, 1, false, &lo, &hi); life_window(6, LM_WATER, 1, false, &wlo, &whi); life_window(40, LM_GROUND, 5, false, &plo, &phi);
        printf("  prey: a 6 kg fox %.3f-%.1f kg, in water %.3f-%.2f kg; a pack of five 40 kg wolves %.2f-%.0f kg\n",
               pow(10, lo), pow(10, hi), pow(10, wlo), pow(10, whi), pow(10, plo), pow(10, phi));
        CHECK(pow(10, lo) < 0.03 && pow(10, hi) > 1 && pow(10, hi) < 2.5, "R4: a fox eats 0.03-1 kg and a little more");
        CHECK(whi < hi - 0.4f && whi > hi - 0.6f, "R4: wider apart in water");
        CHECK(pow(10, phi) >= 40, "R4: a pack takes prey its own size");
    }

    if (argc > 1) lineup(argv[1]);
    printf("fauna: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
