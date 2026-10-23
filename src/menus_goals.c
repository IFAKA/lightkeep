/*
 * menus_goals.c - the PLAN screen and its tabs (plan, keeps and marches, lights, goals, pets), the march
 * claim and the keep founding screens. Part of menus.c.
 */
#define KIT_SCREEN                          /* RGB and raw drawing are off limits here: see UI.md */
#include "kit.h"
#include "menus_int.h"

/* ---------- goals screen: GOALS, LIGHTS (and REQUESTS) tabs ---------- */

#define GOAL_ROWS 7
#define GOAL_STUCK_F (10u * 60 * TARGET_FPS)   /* play with no goal before the next one's how shows (Andersen et al. 2012: help in context, when needed) */
#define LT_VIS 7
/* LIGHTS rows: the next light, the star chart's others near, the seven kinds */
enum { LT_NEXT = 100, LT_KIND0 = 110 };
uint8_t lt_rows[1 + 6 + NWK];
int lt_n, lt_sel, lt_top;
wonder_t lt_near[6];
int lt_nnear;

static void lights_rows(void)
{
    wonder_t w;
    lt_n = 0;
    lt_nnear = 0;
    if (wonders_next(&w)) {
        lt_rows[lt_n++] = LT_NEXT;
        if (has_gift(GF_CHART)) {
            wonder_t all[7];
            int n = wonders_near(all, 7);
            for (int i = 0; i < n && lt_nnear < 6; i++)
                if (all[i].cx != w.cx || all[i].cz != w.cz) { lt_near[lt_nnear] = all[i]; lt_rows[lt_n++] = (uint8_t)lt_nnear++; }
        }
    }
    for (int k = 0; k < NWK; k++) lt_rows[lt_n++] = (uint8_t)(LT_KIND0 + k);
    if (lt_sel >= lt_n) lt_sel = lt_n - 1;
}

static void goals_tabs(uint16_t *fb, rect_t r)
{
    char a[16], b[16], c[16];
    int done = 0;
    for (int g = 0; g < NGOAL; g++) done += (M.goals >> g) & 1;
    ui_fmt(a, sizeof a, "GOALS %d/%d", done, NGOAL);
    ui_fmt(b, sizeof b, "WONDERS %d/%d", ngifts(), NWK);
    ui_fmt(c, sizeof c, "TOWNS %d", keeps_n());
    const char *labels[NTAB_SHOWN] = {plan_on() ? "PLAN *" : "PLAN", c, b, "NIGHTS"};   /* (a: the goal list's, cut) */
    (void)a;
    kit_tabs(fb, r, labels, NTAB_SHOWN, goal_tab);
}

static void draw_goal_list(uint16_t *fb, rect_t r)
{
    for (int row = 0; row < GOAL_ROWS; row++) {
        int g = scroll + row, y = r.y + 28 + row * 17;
        if (g >= NGOAL) break;
        bool ok = (M.goals >> g) & 1;
        kit_text(fb, r.x + 8, y, ok ? "+" : "-", ok ? K_GOOD : K_MUTED);
        kit_text(fb, r.x + 22, y, goal_name[g], ok ? K_MUTED : K_TEXT);
    }
    if (scroll > 0) kit_more(fb, r.x + r.w - 14, r.y + 29, true, K_MUTED);
    if (scroll + GOAL_ROWS < NGOAL) kit_more(fb, r.x + r.w - 14, r.y + 140, false, K_MUTED);
    int ng = next_goal();
    if (ng >= 0 && M.frames - SES.goal_f >= GOAL_STUCK_F) {   /* the how only when stuck: 10 minutes of play with no goal */
        kit_text(fb, r.x + 8, r.y + 156, "HOW:", K_TITLE);
        kit_paragraph(fb, r.x + 56, r.y + 156, r.w - 64, goal_hint[ng], K_TEXT);
    } else if (ng < 0) kit_text_c(fb, r, r.y + 156, "EVERY GOAL DONE", K_GOOD);
}

static void draw_lights(uint16_t *fb, rect_t r)
{
    char t[40];
    const char *help = "";
    for (int k = 0; k < LT_VIS && lt_top + k < lt_n; k++) {
        int i = lt_top + k, row = lt_rows[i], y = r.y + 28 + k * 18;
        bool on = i == lt_sel;
        tone_t c = on ? K_TEXT : K_MUTED;
        if (on) kit_row(fb, r.x + 6, y - 3, r.w - 12, 17);
        t[0] = 0;
        if (row == LT_NEXT || row < LT_NEXT) {
            wonder_t w;
            if (row == LT_NEXT) wonders_next(&w); else w = lt_near[row];
            kit_item(fb, r.x + 10, y - 3, w.gold ? GOLDLIGHT : LIGHT, KI_NORMAL);
            ui_fmt(t, sizeof t, row == LT_NEXT ? "NEXT: %s" : "%s", wonder_name[w.kind]);
            kit_text(fb, r.x + 32, y, t, row == LT_NEXT ? (on ? K_TEXT : K_TITLE) : c);
            ui_fmt(t, sizeof t, "%d %s", wonder_dist(&w), way_word(w.x, w.z));
            kit_text_r(fb, r.x + r.w - 10, y, t, c);
            if (on) help = row == LT_NEXT ? (w.gold ? "A GOLDEN ONE! ITS BEAM IS BLUE" : "FOLLOW ITS BEAM IN THE SKY")
                                          : (w.gold ? "A GOLDEN ONE: A: MAKE IT THE NEXT" : "A: MAKE THIS THE NEXT WONDER");
            continue;
        }
        int kd = row - LT_KIND0;
        bool seen = M.seen >> kd & 1, got = has_gift(kd);
        kit_item(fb, r.x + 10, y - 3, wonder_icon[kd], seen ? KI_NORMAL : KI_SHADOW);
        kit_text(fb, r.x + 32, y, seen ? wonder_name[kd] : "???", c);
        kit_text_r(fb, r.x + r.w - 10, y, got ? gift_name[kd] : seen ? "NOT LIT" : "", got ? K_GOOD : c);
        if (on) help = got ? gift_how[kd][0] : wonder_hint[kd];
    }
    if (lt_top > 0) kit_more(fb, r.x + r.w / 2 - 5, r.y + 22, true, K_MUTED);
    if (lt_top + LT_VIS < lt_n) kit_more(fb, r.x + r.w / 2 - 5, r.y + 28 + LT_VIS * 18 - 3, false, K_MUTED);
    if (!M.awake) help = "THE WONDERS WAKE AFTER A NIGHT";
    ui_fmt(t, sizeof t, "LIT %u   GOLDEN %u   GIFTS %d/%d", M.lit, M.golden, ngifts(), NWK);
    kit_text_c(fb, r, r.y + 158, t, K_TITLE);
    kit_text_c(fb, r, r.y + 178, help, K_INFO);
}

/* NIGHTS: the book's sums, this town's pack, its eight ways by darkness and their answers, its land (siege.c).
   Under them, the town's tame, one a row: A sets the selected one's job, X a warding dog's way (tame.c). */
int nt_sel;
static void draw_nights(uint16_t *fb, rect_t r)
{
    char l[13][48];
    int idx[TAME_TOWN], t = dark_town(), nt = t >= 0 ? tame_of(t, idx) : 0;
    int n = dark_lines(l, 13 - nt);
    for (int i = 0; i < n; i++) kit_text(fb, r.x + 10, r.y + 28 + i * 13, l[i], i == 0 ? K_TITLE : !strncmp(l[i], "THIS", 4) || !strncmp(l[i], "TOWN:", 5) ? K_INFO : K_TEXT);
    if (nt_sel >= nt) nt_sel = nt ? nt - 1 : 0;
    for (int i = 0; i < nt; i++) {
        int q = idx[i], j = tame_job(q), y = r.y + 28 + (n + i) * 13;
        bool on = i == nt_sel;
        char w[48];
        if (on) kit_row(fb, r.x + 6, y - 2, r.w - 12, 12);
        ui_fmt(w, sizeof w, "TAME %s", tame_kind_name[tame_kind(q)]);
        kit_text(fb, r.x + 10, y, w, on ? K_GOOD : K_INFO);
        if (j == TJ_WARD) ui_fmt(w, sizeof w, "%s THE %s WAY", tame_job_name[j], dark_side_name[tame_way(q)]);
        else ui_fmt(w, sizeof w, "%s", tame_job_name[j]);
        kit_text_r(fb, r.x + r.w - 10, y, w, on ? K_GOOD : j == TJ_CARRY && t < MAX_KEEPS ? K_MUTED : K_INFO);   /* (carrying: only a region's road) */
    }
}

static void nights_tab_key(const input_t *in, int dy)
{
    int idx[TAME_TOWN], t = dark_town(), nt = t >= 0 ? tame_of(t, idx) : 0;
    if (!nt) return;
    if (in->pressed & BTN_X) dy = 0;         /* (X here is a dog's way, not the wheel's scroll) */
    nt_sel = (nt_sel + dy + nt) % nt;
    if (in->pressed & BTN_A) { tame_next_job(idx[nt_sel]); sfx(SFX_CLICK); }
    else if (in->pressed & BTN_X) {
        if (tame_job(idx[nt_sel]) == TJ_WARD) { tame_next_way(idx[nt_sel]); sfx(SFX_CLICK); } else sfx(SFX_NO);
    }
}

/* KEEPS: each keep (A sets its work), then the marches (A pays an open one's charter); the works' day, the
   price they are slowest to (the bottleneck), and what the network has. */
int kp_sel;
static float fdist(int x, int z) { float a = (float)x + 0.5f - P.x, b = (float)z + 0.5f - P.z; return (a < 0 ? -a : a) + (b < 0 ? -b : b); }
static int keeps_all_n(void) { int n = 0; for (int s = 0; s < KEEPS_ALL; s++) n += keep_get(s) != NULL; return n; }
static int keep_slot(int i) { for (int s = 0; s < KEEPS_ALL; s++) if (keep_get(s) && !i--) return s; return -1; }
static const char *const work_name[NKW] = {"GATHERS", "TORCHES", "LANTERNS"};

static void res_line(char *t, int n, const char *head, const uint16_t v[NKR])
{
    ui_fmt(t, (size_t)n, "%s", head);
    for (int q = 0; q < NKR; q++)
        if (v[q]) { int len = (int)strlen(t); ui_fmt(t + len, (size_t)(n - len), " %d %s", v[q], keep_res_name[q]); }
}
static void prod_line(char *t, int n, const uint16_t p[NPROD])
{
    for (int q = 0; q < NPROD; q++)
        if (p[q]) { int len = (int)strlen(t); ui_fmt(t + len, (size_t)(n - len), " %d %s%s", p[q], prod_name[q], p[q] == 1 ? "" : "S"); }
}
static void tenths(char *t, int n, int hundredths) { ui_fmt(t, (size_t)n, "%d.%d", hundredths / 100, hundredths % 100 / 10); }

static void keeps_detail(kit_flow_t *f, int n, int nk)
{
    char t[80], u[16];
    if (!n) {
        kit_flow_c(f, K_TEXT, "NO TOWNS YET");
    } else if (kp_sel < nk) {
        int s = keep_slot(kp_sel);
        const keep_t *kp = keep_get(s);
        uint16_t y[NKR];
        keep_land_yield(s, y);
        if (keep_hungry(s)) {
            kit_flow(f, K_BAD, "HUNGRY: NO WHEAT TO EAT, SO IT GATHERS AND MAKES NOTHING TODAY");
        } else if (kp->work) {
            tenths(u, sizeof u, works_rate(s));
            res_line(t, sizeof t, "", works_in[kp->work - 1]);
            char v[80];
            ui_fmt(v, sizeof v, "MAKES %s %s A DAY, EACH:%s", u, prod_name[kp->work - 1], t);
            kit_flow(f, K_INFO, v);
        } else {
            res_line(t, sizeof t, "A DAY:", y);
            kit_flow(f, K_INFO, t);
        }
        if (s < MAX_KEEPS) {
            res_line(t, sizeof t, "STORED THERE:", kp->store);
            if (!strchr(t + 12, ' ')) ui_fmt(t, sizeof t, "STORED THERE: NOTHING YET (IT FILLS AT DAWN)");
        } else {
            const uint16_t *ms = march_store_of(s - MAX_KEEPS);
            res_line(t, sizeof t, "ITS REGION STORES:", ms);
            prod_line(t, sizeof t, ms + NKR);
            if (!strchr(t + 17, ' ')) ui_fmt(t, sizeof t, "ITS REGION STORES: NOTHING (ITS ROADS CARRY IT HOME)");
        }
        kit_flow(f, K_TEXT, t);
        ui_fmt(t, sizeof t, "%s.  A: %s", keep_kind_does[kp->kind], kp->work == KW_LANTERN ? "GATHER" : kp->work ? "MAKE LANTERNS" : "MAKE TORCHES");
        kit_flow(f, K_MUTED, t);
    } else {
        int i = kp_sel - nk, set, ring, sector, st, x, z;
        march_row(i, &set, &ring, &sector, &st, &x, &z);
        if (st == MS_LIVE) {
            uint16_t raw[NKR], prod[NPROD];
            march_charter(i, raw, prod);
            res_line(t, sizeof t, "TO MASTER:", raw);
            prod_line(t, sizeof t, prod);
            bool ok = true;
            for (int q = 0; q < NKR; q++) ok &= keep_have(q) >= raw[q];
            for (int q = 0; q < NPROD; q++) ok &= net_have(NKR + q) >= prod[q];
            ui_fmt(t + strlen(t), sizeof t - strlen(t), ok ? "  A: PAY IT" : "");
            kit_flow(f, ok ? K_GOOD : K_TEXT, t);
            int rec = march_record(set), d = march_days(i), h = march_held(x, z), at;
            at = ui_fmt(t, sizeof t, "TAKEN %d DAY%s AGO.  ", d, d == 1 ? "" : "S");
            at += h >= 3 ? ui_fmt(t + at, sizeof t - (size_t)at, "SAFE: NEXT CIRCLE OPEN.  ") : ui_fmt(t + at, sizeof t - (size_t)at, "HELD %d OF 3 NIGHTS.  ", h < 0 ? 0 : h);
            if (rec >= 0) ui_fmt(t + at, sizeof t - (size_t)at, "BEST: %d", rec);
            else ui_fmt(t + at, sizeof t - (size_t)at, "NEW LAND");
            kit_flow(f, K_MUTED, t);
        } else {
            ui_fmt(t, sizeof t, st == MS_FRONT ? "HOLD 3 NIGHTS IN A REGION INSIDE, THEN TAKE IT: %d LANTERNS" : "TAKE IT AT A BEACON THERE: %d LANTERNS", march_claim_cost(x, z));
            kit_flow(f, st == MS_FRONT ? K_MUTED : K_INFO, t);
            t[0] = 0;
            for (int q = 0; q < NMRULE; q++)
                if (set >> q & 1) { int len = (int)strlen(t); ui_fmt(t + len, sizeof t - (size_t)len, "%s%s: %s", len ? "; " : "", march_rule_name[q], march_rule_does[q]); }
            kit_flow(f, K_MUTED, t);
        }
        char v[72];
        march_land_text(set, ring, v, sizeof v);
        ui_fmt(t, sizeof t, "CIRCLE %d %s", ring, v);
        kit_flow(f, K_TEXT, t);
    }
    int rate[NPROD] = {0};
    for (int s = 0; s < KEEPS_ALL; s++) { const keep_t *kp = keep_get(s); if (kp && kp->work) rate[kp->work - 1] += works_rate(s); }
    char a[16], b[16];
    tenths(a, sizeof a, rate[0]); tenths(b, sizeof b, rate[1]);
    ui_fmt(t, sizeof t, "YOUR TOWNS MAKE %s TORCHES, %s LANTERNS A DAY", a, b);
    kit_flow(f, K_TITLE, t);
    char w[48];
    int d = works_wait(w, sizeof w);
    if (d == -3) ui_fmt(t, sizeof t, "NEXT: TAKE A REGION (PAST %d BLOCKS: WALK IN TO SEE ITS LAND)", 256);
    else if (d < 0) ui_fmt(t, sizeof t, "NEXT: %s", w);
    else if (d == 0) ui_fmt(t, sizeof t, "NEXT: %s, READY NOW", w);
    else ui_fmt(t, sizeof t, "NEXT: %s, YOUR TOWNS NEED %d DAY%s", w, d, d == 1 ? "" : "S");
    kit_flow(f, d == -1 ? K_BAD : d == 0 ? K_GOOD : K_INFO, t);
    uint16_t h[NKR], pr[NPROD];
    for (int q = 0; q < NKR; q++) { int v = keep_have(q); h[q] = (uint16_t)(v > 9999 ? 9999 : v); }
    res_line(t, sizeof t, "YOU HAVE:", h);
    kit_flow(f, K_INFO, t);
    for (int q = 0; q < NPROD; q++) pr[q] = (uint16_t)net_have(NKR + q);
    ui_fmt(t, sizeof t, "AND %d TORCHES, %d LANTERNS.  REGIONS TAKEN: %d", pr[0], pr[1], marches_claimed());
    kit_flow(f, K_INFO, t);
}

static void draw_keeps(uint16_t *fb, rect_t r)
{
    char t[80];
    int nk = keeps_all_n(), n = nk + marches_rows();
    if (kp_sel >= n) kp_sel = n ? n - 1 : 0;
    int top = kp_sel > 4 ? kp_sel - 4 : 0;
    for (int k = 0; k < 5 && top + k < n; k++) {
        int i = top + k, y = r.y + 28 + k * 17;
        bool on = i == kp_sel;
        if (on) kit_row(fb, r.x + 6, y - 3, r.w - 12, 16);
        if (i < nk) {
            int s = keep_slot(i);
            const keep_t *kp = keep_get(s);
            ui_fmt(t, sizeof t, "%d %s%s, %s", i + 1, s >= MAX_KEEPS ? "REGION " : "", keep_kind_name[kp->kind], keep_hungry(s) ? "HUNGRY" : work_name[kp->work]);
            kit_text(fb, r.x + 10, y, t, on ? K_TEXT : K_MUTED);
            ui_fmt(t, sizeof t, "%d %s", (int)(fdist(kp->x, kp->z)), way_word(kp->x, kp->z));
        } else {
            int set, ring, sector, st, x, z;
            march_row(i - nk, &set, &ring, &sector, &st, &x, &z);
            ui_fmt(t, sizeof t, "%s", st == MS_LIVE ? "YOURS " : "");     /* (compact: a triple and its way fit a row) */
            for (int q = 0; q < NMRULE; q++)
                if (set >> q & 1) { int len = (int)strlen(t); ui_fmt(t + len, sizeof t - (size_t)len, "%s%s", len && t[len - 1] != ' ' ? "+" : "", march_rule_name[q]); }
            kit_text(fb, r.x + 10, y, t, on ? K_TEXT : st == MS_LIVE ? K_INFO : K_MUTED);
            ui_fmt(t, sizeof t, "%d %s", (int)(fdist(x, z)), way_word(x, z));
        }
        kit_text_rs(fb, r.x + r.w - 10, y + 4, t, on ? K_TEXT : K_MUTED, 2);
    }
    rect_t box = { r.x + 10, r.y + 114, r.w - 20, r.h - 114 - 30 };
    kit_flow_t f;
    kit_flow_begin(&f, 0, box, 0);
    keeps_detail(&f, n, nk);
    kf_top = kit_flow_fit(&f, kf_top);
    kit_flow_begin(&f, fb, box, kf_top);
    keeps_detail(&f, n, nk);
    kit_flow_end(&f);
}

void towns_focus(int slot)             /* opened from a town's beacon: the TOWNS tab, that town selected */
{
    int row = 0;
    for (int s = 0; s < slot && s < KEEPS_ALL; s++) row += keep_get(s) != NULL;
    goal_tab = TAB_KEEPS; kp_sel = row;
}

static void keeps_tab_a(void)
{
    int nk = keeps_all_n();
    if (kp_sel < nk) {
        int s = keep_slot(kp_sel);
        keep_set_work(s, (keep_get(s)->work + 1) % NKW);
        sfx(SFX_CLICK);
        return;
    }
    int set, ring, sector, st, x, z;
    if (!march_row(kp_sel - nk, &set, &ring, &sector, &st, &x, &z)) return;
    if (st == MS_LIVE && march_deliver(kp_sel - nk)) { sfx(SFX_OK); return; }
    sfx(SFX_NO);
}

/* FOUND A KEEP (a BEACON placed under the sky, or pressed before it was founded): the land's day,
   then the four kinds, each with what it would make here, its effect and its cost against what you have.
   Past the home ring the beacon is in a march: claim it (its first keep, a ROAD), found one of its four,
   or read why not. */
int kf_x, kf_y, kf_z, kf_sel, kf_state, kf_top;
static uint16_t kf_site[NKR];
static int kf_shared;
void keep_spot(int x, int y, int z)
{
    int ring, sector;
    kf_x = x; kf_y = y; kf_z = z; kf_sel = 0; kf_top = 0;
    march_see(x, z);
    kf_state = march_at(x, z, &ring, &sector);
    keep_site(x, z, kf_site, &kf_shared);
}

/* both screens write their text through one kit flow: wrapped to the panel, scrolled, drawn after a measuring pass */
#define FLOW_BOX(r) ((rect_t){ (r).x + 12, (r).y + 28, (r).w - 24, (r).h - 28 - 30 })

static void claim_text(kit_flow_t *f)
{
    char t[96], m[40], v[96];
    int ring, sector, set = march_rules(kf_x, kf_z);
    march_at(kf_x, kf_z, &ring, &sector);
    march_title(set, m, sizeof m);
    if (kf_state == MS_LOCKED) {
        kit_flow_gap(f, 2);
        kit_flow_c(f, K_TEXT, "THIS LAND IS NOT YET KNOWN");
        ui_fmt(t, sizeof t, "TAKE A REGION IN CIRCLE %d TO OPEN CIRCLE %d", ring - 1, ring);
        kit_flow_c(f, K_INFO, t);
        return;
    }
    march_land_text(set, ring, t, sizeof t);
    ui_fmt(v, sizeof v, "CIRCLE %d, %s", ring, t);
    kit_flow_c(f, K_INFO, v);
    kit_flow_gap(f, 1);
    for (int q = 0; q < NMRULE; q++)
        if (set >> q & 1) {
            ui_fmt(t, sizeof t, "%s: %s%s", march_rule_name[q], march_rule_does[q], march_mastered(q) ? " (MASTERED)" : "");
            kit_flow(f, K_TEXT, t);
        }
    kit_flow_gap(f, 1);
    if (kf_state == MS_SETTLED || kf_state == MS_FULL) {
        kit_flow(f, K_MUTED, kf_state == MS_FULL ? "IT HAS ITS FOUR TOWNS" : "FINISHED: IT SENDS WHAT IT MAKES TO YOUR TOWNS");
        return;
    }
    uint16_t raw[NKR], prod[NPROD], mul[NKR], yv[NKR];
    march_land(set, ring, mul);
    for (int q = 0; q < NKR; q++) yv[q] = (uint16_t)(kf_site[q] * mul[q] / 100);
    res_line(t, sizeof t, "ITS FIRST TOWN, A ROAD HERE, A DAY:", yv);
    kit_flow(f, K_TEXT, t);
    kit_flow(f, K_MUTED, "IT STORES ITS OWN: EACH ROAD CARRIES SOME HOME AT DAWN");
    kit_flow_gap(f, 1);
    march_charter_at(kf_x, kf_z, raw, prod);
    res_line(t, sizeof t, "TO MASTER IT, BRING:", raw);
    prod_line(t, sizeof t, prod);
    kit_flow(f, K_INFO, t);
    int kg, pk = dark_land_hunters(kf_x, kf_z, &kg);
    if (kg >= DEN_BIG_KG) ui_fmt(t, sizeof t, "NIGHTS HERE: ITS HUNTERS IN PACKS OF %d, %d KG", pk, kg);
    else ui_fmt(t, sizeof t, "NIGHTS HERE: ITS HUNTERS ARE SMALL");
    kit_flow(f, K_MUTED, t);
    int rec = march_record(set);
    if (rec >= 0) ui_fmt(t, sizeof t, "YOUR BEST FOR THIS LAND: MASTERED IN %d DAYS", rec);
    else ui_fmt(t, sizeof t, "A KIND OF LAND NEW TO YOU");
    kit_flow(f, K_MUTED, t);
    kit_flow_gap(f, 1);
    int c = march_claim_cost(kf_x, kf_z), have = net_have(NKR + NP_LANTERN);
    if (kf_state == MS_FRONT) ui_fmt(t, sizeof t, "MASTER AN OPEN REGION FIRST (AT MOST %d WAIT)", MARCH_FRONT);
    else ui_fmt(t, sizeof t, "IT COSTS %d LANTERNS.  YOU HAVE %d", c, have);
    kit_flow(f, kf_state == MS_OPEN && have >= c ? K_GOOD : K_BAD, t);
    if (kf_state == MS_OPEN && have < c) kit_flow(f, K_MUTED, "SET A TOWN TO MAKE LANTERNS: PAUSE, PLAN, TOWNS, A");
}

static void found_text(kit_flow_t *f)
{
    char t[96];
    int mt, live = march_keep_cost_mul(kf_x, kf_z, &mt);
    uint16_t land[NKR];
    memcpy(land, kf_site, sizeof land);
    if (live) {
        int ring, sector;
        uint16_t mul[NKR];
        march_at(kf_x, kf_z, &ring, &sector);
        march_land(march_rules(kf_x, kf_z), ring, mul);
        for (int q = 0; q < NKR; q++) land[q] = (uint16_t)(kf_site[q] * mul[q] / 100);
    }
    res_line(t, sizeof t, "THIS LAND A DAY:", land);
    if (!strchr(t + 15, ' ')) ui_fmt(t, sizeof t, "THIS LAND A DAY: NOTHING");
    kit_flow(f, K_INFO, t);
    ui_fmt(t, sizeof t, "HELD BY YOUR OTHER TOWNS: %d%%   HUNTERS: A PACK OF %d", kf_shared, dark_pack_at(kf_x, kf_z));
    kit_flow(f, kf_shared >= 50 ? K_BAD : K_MUTED, t);
    uint16_t h[NKR];
    for (int q = 0; q < NKR; q++) { int v = keep_have_at(q, kf_x, kf_z); h[q] = (uint16_t)(v > 9999 ? 9999 : v); }
    res_line(t, sizeof t, live ? "YOU HAVE (BAG AND THE REGION'S STORAGE):" : "YOU HAVE (BAG AND STORAGE):", h);
    kit_flow(f, K_TEXT, t);
    kit_flow_gap(f, 1);
    for (int k = 0; k < NKD; k++) {
        bool on = k == kf_sel, ok = keep_afford(k, kf_x, kf_z);
        uint16_t c[NKR], yv[NKR];
        keep_cost(k, kf_x, kf_z, c);
        res_line(t, sizeof t, "", c);
        char u[96];
        ui_fmt(u, sizeof u, "%s  %s", keep_kind_name[k], t + 1);
        kit_flow_hi(f, on);
        kit_flow(f, on ? (ok ? K_GOOD : K_BAD) : K_MUTED, u);
        kit_flow(f, on ? K_INFO : K_MUTED, keep_kind_does[k]);
        keep_yield(k, land, yv);
        res_line(t, sizeof t, "A DAY:", yv);
        kit_flow(f, on ? K_TEXT : K_MUTED, t);
        kit_flow_hi(f, false);
        kit_flow_gap(f, 1);
    }
}

void draw_keep_found(uint16_t *fb)
{
    rect_t r = GOALS_R, box = FLOW_BOX(r);
    char t[80];
    bool claim = kf_state != MS_HOME && kf_state != MS_LIVE;
    kit_panel(fb, r);
    if (claim) {
        int ring, sector, set = march_rules(kf_x, kf_z);
        march_at(kf_x, kf_z, &ring, &sector);
        if (kf_state == MS_LOCKED) ui_fmt(t, sizeof t, "CIRCLE %d", ring);
        else {
            char m[40];
            march_title(set, m, sizeof m);
            ui_fmt(t, sizeof t, kf_state == MS_OPEN || kf_state == MS_FRONT ? "TAKE THE %s REGION" : "THE %s REGION", m);
        }
    } else {
        int mt, live = march_keep_cost_mul(kf_x, kf_z, &mt);
        if (live) ui_fmt(t, sizeof t, "BUILD REGION TOWN %d OF 4", mt);
        else ui_fmt(t, sizeof t, "BUILD TOWN %d", keeps_n() + 1);
    }
    kit_text_c(fb, r, r.y + 8, t, K_TITLE);
    kit_flow_t f;
    kit_flow_begin(&f, 0, box, 0);
    if (claim) claim_text(&f); else found_text(&f);
    kf_top = kit_flow_fit(&f, claim ? kf_top : 0);
    kit_flow_begin(&f, fb, box, kf_top);
    if (claim) claim_text(&f); else found_text(&f);
    kit_flow_end(&f);
    if (claim) {
        bool ok = kf_state == MS_OPEN && net_have(NKR + NP_LANTERN) >= march_claim_cost(kf_x, kf_z);
        kit_text_c(fb, r, r.y + r.h - 22, kf_state != MS_OPEN ? HINT("B: BACK", "ESC: BACK") : ok ? HINT("A: TAKE IT   B: LATER", "SPACE: TAKE IT   ESC: LATER")
                                                                                       : HINT("NOT ENOUGH YET   B: LATER", "NOT ENOUGH YET   ESC: LATER"), K_MUTED);
        return;
    }
    kit_text_c(fb, r, r.y + r.h - 22, keep_afford(kf_sel, kf_x, kf_z) ? HINT("A: BUILD IT   B: LATER", "SPACE: BUILD IT   ESC: LATER")
                                                                        : HINT("NOT ENOUGH YET   B: LATER", "NOT ENOUGH YET   ESC: LATER"), K_MUTED);
}

void keep_found_update(const input_t *in, int dy)
{
    if (kf_state != MS_HOME && kf_state != MS_LIVE) {
        kf_top += dy; if (kf_top < 0) kf_top = 0;
        if (kf_state == MS_OPEN && (in->pressed & BTN_A)) {
            if (!march_claim(kf_x, kf_y, kf_z)) { sfx(SFX_NO); return; }
            char a[48], m[40];
            march_title(march_rules(kf_x, kf_z), m, sizeof m);
            ui_fmt(a, sizeof a, "THE %s REGION IS YOURS", m);
            sfx(SFX_OK);
            close_menu();
            toast_now(a, "ITS ROAD CARRIES ITS LAND HOME");
            return;
        }
        if (in->pressed & (BTN_A | BTN_B | BTN_START)) { sfx(SFX_BACK); close_menu(); }
        return;
    }
    kf_sel = (kf_sel + dy + NKD) % NKD;
    if (dy) return;
    if (in->pressed & BTN_A) {
        int mt, live = march_keep_cost_mul(kf_x, kf_z, &mt);
        if (!keep_found(kf_x, kf_y, kf_z, kf_sel)) { sfx(SFX_NO); return; }
        char a[32];
        if (live) ui_fmt(a, sizeof a, "REGION TOWN %d: %s", mt, keep_kind_name[kf_sel]);
        else ui_fmt(a, sizeof a, "TOWN %d: %s", keeps_n(), keep_kind_name[kf_sel]);
        sfx(SFX_OK);
        close_menu();
        toast_now(a, live ? "ITS GOODS GO TO THE REGION AT DAWN" : "ITS LAND FILLS ITS STORAGE AT DAWN");
        return;
    }
    if (in->pressed & (BTN_B | BTN_START)) { sfx(SFX_BACK); close_menu(); toast_now("THE BEACON WAITS", "PRESS A ON IT TO BUILD THE TOWN"); }   /* answer */
}

void draw_goals(uint16_t *fb)
{
    rect_t r = GOALS_R;
    kit_panel(fb, r);
    goals_tabs(fb, r);
    if (goal_tab == TAB_PLAN) plan_tab_draw(fb, r);
    else if (goal_tab == TAB_KEEPS) draw_keeps(fb, r);
    else if (goal_tab == TAB_GOALS) draw_goal_list(fb, r);
    else if (goal_tab == TAB_LIGHTS) draw_lights(fb, r);
    else draw_nights(fb, r);
    const char *h = goal_tab == TAB_PLAN ? HINT("A: CHOOSE   L/R: TABS   B: BACK", "SPACE: CHOOSE  Q/R: TABS  ESC") :
                    goal_tab == TAB_LIGHTS ? HINT("A: GUIDE ME   L/R: TABS   B: BACK", "SPACE: GUIDE ME  Q/R: TABS  ESC") :
                    goal_tab == TAB_KEEPS ? HINT("A: SET JOB OR PAY  L/R: TABS  B: BACK", "SPACE: SET JOB OR PAY  Q/R: TABS  ESC") :
                    goal_tab == TAB_NIGHTS && dark_town() >= 0 && tame_of(dark_town(), NULL) ? HINT("A: SET JOB X: WAY L/R: TABS B: BACK", "SPACE: SET JOB X: WAY Q/R: TABS") :
                                             HINT("L/R: TABS   B: BACK", "Q/R: TABS   ESC: BACK");
    kit_text_c(fb, r, r.y + r.h - 22, h, K_MUTED);
}

void goals_update(const input_t *in, int dy)
{
    if (in->pressed & (BTN_L | BTN_R)) {
        tab_from = goal_tab; tab_dir = in->pressed & BTN_R ? 1 : -1; tab_t = TAB_WIPE;
        goal_tab = (goal_tab + (in->pressed & BTN_R ? 1 : NTAB_SHOWN - 1)) % NTAB_SHOWN;   /* the plan, the towns, the wonders, the nights */
        lt_sel = lt_top = 0;
        if (goal_tab == TAB_PLAN) plan_tab_open();
        sfx(SFX_CLICK);
    }
    if (goal_tab == TAB_PLAN) {
        if (plan_tab_update(in, dy)) { menu_open(SC_PLAY, 0); return; }
        if (!dy && (in->pressed & (BTN_B | BTN_START))) { sfx(SFX_BACK); menu_pop(); }
        return;
    }
    if (goal_tab == TAB_KEEPS) {
        int n = keeps_all_n() + marches_rows();
        if (n) kp_sel = (kp_sel + dy + n) % n;
        if (dy) kf_top = 0;
        kf_top += (in->pressed & BTN_Y ? 1 : 0) - (in->pressed & BTN_X ? 1 : 0);   /* the detail below scrolls when it is long */
        if (kf_top < 0) kf_top = 0;
        if (!dy && (in->pressed & BTN_A)) keeps_tab_a();
        else if (in->pressed & (BTN_B | BTN_START)) { sfx(SFX_BACK); menu_pop(); }
        return;
    }
    if (goal_tab == TAB_NIGHTS) {
        nights_tab_key(in, dy);
        if (in->pressed & (BTN_B | BTN_START)) { sfx(SFX_BACK); menu_pop(); }
        return;
    }
    if (goal_tab == TAB_GOALS) {
        scroll += dy;
        if (scroll > NGOAL - GOAL_ROWS) scroll = NGOAL - GOAL_ROWS;
        if (scroll < 0) scroll = 0;
        if (in->pressed & (BTN_A | BTN_B | BTN_START)) menu_pop();
        return;
    }
    lights_rows();
    lt_sel = (lt_sel + dy + lt_n) % lt_n;
    if (lt_sel < lt_top) lt_top = lt_sel;
    if (lt_sel >= lt_top + LT_VIS) lt_top = lt_sel - LT_VIS + 1;
    if (dy) return;
    int row = lt_rows[lt_sel];
    if (in->pressed & BTN_A) {
        wonder_t w;
        if (row == LT_NEXT && wonders_next(&w)) {
            if (guide_to(SP_LIGHT, 0, w.x, w.y, w.z)) { sfx(SFX_OK); menu_open(SC_PLAY, 0); toast_now("FOLLOW THE MARKER TO", wonder_name[w.kind]); }   /* answer */
            return;
        }
        if (row < LT_NEXT) { wonders_choose(&lt_near[row]); lt_sel = 0; sfx(SFX_OK); return; }
        sfx(SFX_CLICK);
        return;
    }
    if (in->pressed & (BTN_B | BTN_START)) { sfx(SFX_BACK); menu_pop(); }
}

