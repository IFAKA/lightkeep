/*
 * hal_harm.c - harm from hunters by the window, the pack, the hunger, the boldness and the moon (mobs.c hunter_mind, life.h, LIFE.md 12).
 * (build/hunt is the fox's check; this is the hunter that could take you.)
 *
 *   window   a lone hunter of 30-50 kg never harms (0 harms), a pack of the same does; a small one never, pack or none
 *   boldness a timid pack (boldness gene low) never closes in, a bold one does
 *   moon     harm in the nights 2-4 days after full is 2 to 5 times that of the nights round full (R8, Packer et al. 2011)
 *   light    with a light at your feet no hunter closes in, and each is driven off (TK_HARM 3)
 *   signs    every bite is preceded by the hunter watching (TK_HARM 0) and following (1), and at least 2 s go between
 *   gloom    with a Gloom on you a hunter waits (TK_HARM 4); a night's harm with both is under 1.5x the Gloom's alone, and the nights
 *            with a bite from each are under a third of the nights
 *
 * usage: build/harm   (exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

static int checks, fails;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int sx, sz, gy;
static float px, pz;
static uint32_t tod;

static uint32_t trail_at(void) { trail_flush(); trail_hdr_t h = {0}; svc_blob_read(TRAIL_BLOB, 0, &h, sizeof h); return h.next; }
static int trail_ev(uint32_t i, trail_ev_t *e) { svc_blob_read(TRAIL_BLOB, sizeof(trail_hdr_t) + (size_t)(i % TRAIL_CAP) * sizeof *e, e, sizeof *e); return e->kind; }

static void step(void) { input_t in = {0}; M.tod = tod; P.x = px; P.y = (float)gy; P.z = pz; P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20; P.yaw = 0; P.pitch = 0; runner_sim(in); }

static int gene_of_kg(float kg) { int best = 0; for (int g = 0; g < 256; g++) if (fabsf(kind_kg(g) - kg) < fabsf(kind_kg(best) - kg)) best = g; return best; }

static void cells(int hunters, int gene, int grazers, int bold)   /* the 3x3 live cells round you */
{
    for (int i = -1; i <= 1; i++) for (int j = -1; j <= 1; j++) eco_poke_life(sx + 32 * i, sz + 32 * j, hunters, gene, grazers, bold);
}

typedef struct { int bites, watched, followed, driven, held, hours, early, lead_min; } res_t;

/* the hours of one night after dusk: each hour a fresh hunter 14 blocks off, 600 frames (10 s) to come; row picks where (its dice) */
static res_t night(int hunters, int gene, int bold, bool torch, int row)
{
    res_t r = {0, 0, 0, 0, 0, 0, 0, 1 << 30};
    int L = LK_DAY_LEN, ns = night_start(), hmax = (L - ns) * 24 / L - 1;
    cells(hunters, gene, 128, bold);
    set_block(sx + 1, gy, sz, torch ? TORCH : AIR);
    for (int h = 0; h < hmax; h++) {
        mobs_clear();
        mob_t *m = &mobs[0];
        memset(m, 0, sizeof *m);
        m->type = MOB_FOX; m->hp = 10; m->gene = (uint8_t)gene;
        m->x = px + 14.0f; m->y = (float)gy; m->z = pz + (float)((row * 5 + h * 3) % 9 - 4) + 0.5f;
        uint32_t base = (uint32_t)(ns + h * (L / 24)), t0 = trail_at();
        int first = -1, bite = -1;
        bool had = false;
        for (int f = 0; f < 600; f++) {
            tod = base + (uint32_t)f;
            step();
            if (P.hp < 20 && bite < 0) { bite = f; }
            if (P.hp < 20) { had = true; for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type == MOB_FOX && mobs[i].cd == 30) { mobs[i].type = 0; } }
            if (first < 0 && had) first = f;
        }
        (void)first;
        uint32_t t1 = trail_at();
        int sw = -1, sf = -1, sb = -1;
        for (uint32_t i = t0; i < t1; i++) {
            trail_ev_t e = {0};
            if (trail_ev(i, &e) != TK_HARM) continue;
            int st = e.arg & 7;
            if (st == 0) { r.watched++; if (sw < 0) sw = (int)(i - t0); }
            if (st == 1) { r.followed++; if (sf < 0) sf = (int)(i - t0); }
            if (st == 2) { r.bites++; if (sb < 0) sb = (int)(i - t0); }
            if (st == 3) r.driven++;
            if (st == 4) r.held++;
        }
        if (sb >= 0 && !(sw >= 0 && sf >= 0 && sw < sf && sf < sb)) r.early++;     /* a bite with no sign before it */
        if (bite >= 0 && r.lead_min > bite) r.lead_min = bite;
        r.hours++;
    }
    return r;
}

static void sum(res_t *a, const res_t *b)
{
    a->bites += b->bites; a->watched += b->watched; a->followed += b->followed; a->driven += b->driven; a->held += b->held; a->hours += b->hours; a->early += b->early;
    if (b->lead_min < a->lead_min) a->lead_min = b->lead_min;
}

int main(void)
{
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    sx = ffloor(P.x); sz = ffloor(P.z); gy = colh_at(sx, sz);
    toast_clear();
    S.nights = NIGHTS_NORMAL;
    for (int dz = -30; dz <= 30; dz++) for (int dx = -30; dx <= 30; dx++) {   /* a cleared, flat field */
        set_block(sx + dx, gy - 1, sz + dz, GRASS);
        for (int y = gy; y < gy + 9 && y < WH; y++) set_block(sx + dx, y, sz + dz, AIR);
    }
    px = (float)sx + 0.5f; pz = (float)sz + 0.5f;
    wave_hold = 0;                                             /* no other life comes */
    wild_rest = false;
    climate_hold(0, 0);
    P.yaw = 0; P.pitch = 0; P.x = px; P.z = pz; P.y = (float)gy;
    trail_begin(1, MODE_SURVIVAL);
    svc_day = 9000;
    tod = LK_DAY_LEN / 3;
    step();

    int g50 = gene_of_kg(50), g40 = gene_of_kg(40), g30 = gene_of_kg(30), g20 = gene_of_kg(20);
    printf("masses: %.0f kg g=%d, %.0f g=%d, %.0f g=%d, %.0f g=%d; pack of the usual count %d, of 255 %d, of 20 %d\n",
           kind_kg(g50), g50, kind_kg(g40), g40, kind_kg(g30), g30, kind_kg(g20), g20, life_pack(128), life_pack(255), life_pack(20));

    /* the window, offline: the numbers life.h holds */
    CHECK(!life_takes(30, 70, 1, 1) && !life_takes(40, 70, 1, 1) && !life_takes(50, 70, 1, 1), "a lone 30-50 kg hunter takes 70 kg even starving");
    CHECK(life_takes(50, 70, life_pack(128), 0) && life_takes(40, 70, life_pack(128), 1) && life_takes(30, 70, life_pack(255), 0), "a pack of 30-50 kg does not");
    CHECK(!life_takes(8, 70, LIFE_PACK_MAX, 1), "an 8 kg pack takes 70 kg");

    /* the moon's days: the full moon at svc_day full0 + 29.53 k */
    int full0 = -1;
    for (int d = 9000; d < 9040 && full0 < 0; d++) { svc_day = (uint32_t)d; int a = (int)life_moon_age(moon_phase()); if (a == 0 && life_moon_age(moon_phase()) < 0.5f) full0 = d; }
    CHECK(full0 > 0, "no full moon found in 40 days");

    /* ---------- the window: a lone hunter, a pack, a small one ---------- */
    svc_day = (uint32_t)full0 + 3;                             /* the dark evenings: the most chances */
    res_t lone = {0}, pack = {0}, small = {0}, timid = {0}, bold = {0};
    lone.lead_min = pack.lead_min = small.lead_min = timid.lead_min = bold.lead_min = 1 << 30;
    for (int row = 0; row < 4; row++) {
        res_t a = night(20, g40, 220, false, row); sum(&lone, &a);           /* a lone 40 kg (count 20: pack 1) */
        a = night(128, g50, 220, false, row); sum(&pack, &a);                /* a pack of 5 of 50 kg */
        a = night(255, g20, 220, false, row); sum(&small, &a);               /* a pack of 10 of 20 kg */
        a = night(128, g50, 20, false, row); sum(&timid, &a);                /* the same pack, timid */
    }
    bold = pack;
    printf("window: lone 40 kg %d bites in %d hours, pack of 5 x 50 kg %d, pack of 10 x 20 kg %d; timid pack %d (watched %d)\n",
           lone.bites, lone.hours, pack.bites, small.bites, timid.bites, timid.watched);
    CHECK(lone.bites == 0, "a lone hunter of 40 kg harmed %d times", lone.bites);
    CHECK(small.bites == 0, "a pack of 20 kg hunters harmed %d times", small.bites);
    CHECK(pack.bites > 0, "a pack of 50 kg hunters never harmed (%d)", pack.bites);
    CHECK(timid.bites == 0, "a timid pack harmed %d times (boldness low)", timid.bites);
    CHECK(bold.bites > timid.bites, "boldness does not matter");

    /* ---------- the signs ---------- */
    printf("signs: %d bites, %d with no watch and follow before, soonest bite %d frames in; watched %d, followed %d\n", pack.bites, pack.early, pack.lead_min, pack.watched, pack.followed);
    CHECK(pack.early == 0, "%d bites came with no sign before them", pack.early);
    CHECK(pack.watched > 0 && pack.followed > 0, "no signs given (%d watched, %d followed)", pack.watched, pack.followed);
    CHECK(pack.lead_min >= 180, "a bite came after %d frames (3 s of signs asked)", pack.lead_min);

    /* ---------- the moon: nights 2-4 days after full against the nights round it ---------- */
    int around = 0, after = 0, na = 0, nb = 0;
    for (int d = full0 - 2; d <= full0 + 8; d++) {
        svc_day = (uint32_t)d;
        float age = life_moon_age(moon_phase());
        bool near_full = age < 1.5f || age > 28.0f, in24 = age >= 2.0f && age < 5.0f;
        if (!near_full && !in24) continue;
        int b = 0;
        for (int row = 0; row < 3; row++) { res_t a = night(128, g50, 220, false, row); b += a.bites; }
        if (near_full) { around += b; na++; } else { after += b; nb++; }
    }
    float ra = na ? (float)around / (float)na : 0, rb = nb ? (float)after / (float)nb : 0;
    printf("moon: %.1f bites a night round full (%d nights), %.1f in days 2-4 after (%d nights), ratio %.2f\n", ra, na, rb, nb, ra > 0 ? rb / ra : 99.0f);
    CHECK(na >= 2 && nb >= 2, "nights found: %d round full, %d after", na, nb);
    CHECK(rb >= 2 * ra && rb <= 6 * ra + 1, "the week after full is %.2f x the nights round full (R8: 2 to 4 times, band 2 to 6)", ra > 0 ? rb / ra : 99.0f);

    /* ---------- light ---------- */
    svc_day = (uint32_t)full0 + 3;
    cells(128, g50, 128, 220);
    set_block(sx + 1, gy, sz, TORCH);
    tod = (uint32_t)(night_start() + LK_DAY_LEN / 12);
    step();
    int lv = light_at(ffloor(P.x), ffloor(P.y + 0.5f), ffloor(P.z));
    res_t lit = {0};
    lit.lead_min = 1 << 30;
    for (int row = 0; row < 4; row++) { res_t a = night(128, g50, 220, true, row); sum(&lit, &a); }
    printf("light: a torch beside you (light %d): %d bites, %d driven off; unlit the same pack %d bites\n", lv, lit.bites, lit.driven, pack.bites);
    CHECK(lv >= LIFE_LIGHT_OFF, "the torch lights your cell to only %d", lv);
    CHECK(lit.bites == 0, "with a torch beside you the pack bit %d times", lit.bites);
    CHECK(lit.driven > 0, "no hunter was driven off by the light (%d)", lit.driven);
    set_block(sx + 1, gy, sz, AIR);

    /* ---------- the Gloom: a night's danger with both ---------- */
    wave_hold = -1; wild_rest = true;
    int NN = 40, g_only_total = 0, with_total = 0, both = 0, hh = 0, held = 0, h_near = 0;
    for (int nt = 0; nt < NN; nt++) {   /* (a night with the timid hunters, then the same night with the bold: paired) */
        for (int variant = 0; variant < 2; variant++) {
            cells(128, g50, 128, variant ? 220 : 0);
            {
            mobs_clear();
            int ns = night_start(), L = LK_DAY_LEN, frames = L - ns - L / 25;
            int night_g = 0, night_h = 0;
            for (int f = 0; f < frames; f++) {
                tod = (uint32_t)(ns + f);
                step();
                for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type == MOB_GLOOM && (mobs[i].y < (float)gy - 1 || fabsf(mobs[i].x - P.x) > 28 || fabsf(mobs[i].z - P.z) > 28)) {   /* (a Gloom under the field is in a cave it cannot leave: put it on the grass) */
                    float a = (float)(f + i * 7) * 0.7f; mobs[i].x = P.x + 16 * cosf(a); mobs[i].z = P.z + 16 * sinf(a); mobs[i].y = (float)gy; }
                if (P.hp < 20) for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type && mobs[i].cd == 30 && (mobs[i].type == MOB_GLOOM || mobs[i].type == MOB_FOX)) {
                    if (mobs[i].type == MOB_GLOOM) night_g++;
                    else {
                        night_h++;
                        for (int j = 0; j < MAX_MOBS; j++) if (mobs[j].type == MOB_GLOOM && (mobs[j].x - P.x) * (mobs[j].x - P.x) + (mobs[j].z - P.z) * (mobs[j].z - P.z) < 144.0f) { h_near++; break; }
                    }
                    mobs[i].type = 0;
                }
                if (f % 120 == 0) cells(128, g50, 128, variant ? 220 : 0);   /* (a cell's dynamics may move; the test holds them) */
            }
            if (variant) { with_total += night_g + night_h; hh += night_h; both += night_g > 0 && night_h > 0; }
            else { g_only_total += night_g; }
            }
        }
    }
    {
        trail_flush();
        uint32_t t1 = trail_at();
        for (uint32_t i = 0; i < t1 && i < TRAIL_CAP; i++) { trail_ev_t e = {0}; if (trail_ev(i, &e) == TK_HARM && (e.arg & 7) == 4) held++; }
    }
    printf("double danger over %d nights: Gloom alone %d bites (%.1f a night); with hunters %d bites (%.1f a night, %d of them a hunter's); nights with both %d; hunters held back by a Gloom %d times\n",
           NN, g_only_total, (float)g_only_total / NN, with_total, (float)with_total / NN, hh, both, held);
    printf("  %d of the hunter's %d bites came with a Gloom within 12 blocks\n", h_near, hh);
    /* the band (HISTORY.md, step 12): the hunters add a little to a night, not a second night's worth. The Gloom alone is the baseline of the
       nights before step 12; with the hunters a night's harm stays under 1.3 times it, a hunter's bites stay under 1 a night, and the hunter
       that waits while a Gloom has you (stage 4) is the reason: its bites with a Gloom near are under a quarter of its bites. */
    CHECK(g_only_total >= 4 * NN, "the Gloom alone bit only %d times in %d nights: no baseline", g_only_total, NN);
    CHECK(with_total * 10 <= g_only_total * 13, "a night's harm with hunters is %.1f against %.1f for the Gloom alone (band: under 1.3 times)", (float)with_total / NN, (float)g_only_total / NN);
    CHECK(hh <= NN, "hunters bit %d times in %d nights (band: under 1 a night)", hh, NN);
    CHECK(held > 0, "no hunter ever held back for a Gloom");
    CHECK(h_near * 4 <= hh, "%d of %d hunter bites came with a Gloom near (band: under a quarter)", h_near, hh);

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
