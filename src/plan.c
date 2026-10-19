/*
 * plan.c - the player's own plan: "next I want to...", one at a time, kept
 * with the spot it was made at, said back at the goodbye card and the welcome.
 *
 * Why: an intention the player formed in play is the strongest prompt there
 * is (they wrote it), and people resume what they left unfinished on their own
 * (Ovsiankina); self-set goals score best on autonomy. The ptop reason players
 * leave a sandbox is that making your own fun is tiring: nothing holds the
 * intention between visits. This holds it. Nothing checks it and nothing is
 * won by finishing it: DONE is the player's word, answered with hearts from
 * the pets near and a chime. A plan is picked from ideas built from the state
 * here and now (typing on a pad is the last resort; MY OWN WORDS remains).
 *
 * The PLAN tab of Pause > GOALS: with no plan, the ideas; with one, the plan,
 * DONE, CHANGE IT and GUIDE ME (when it has a spot). PLACES lists MY PLAN.
 */
#define KIT_SCREEN                          /* RGB and raw drawing are off limits here: see UI.md */
#include "kit.h"

static const char *const idea_text[NPK] = {
    "", "BUILD HERE", "DIG DOWN HERE", "COME BACK HERE AT NIGHT", "FINISH THE FARM", "LIGHT THE NEXT LIGHT",
    "A PHOTO FOR", "FIND A SKY GEM", "MAKE A HOME HERE", "EXPLORE THAT WAY", "MY OWN WORDS",
};
static const char *const idea_help[NPK] = {
    "", "THIS SPOT, KEPT FOR NEXT TIME", "A MINE STARTS HERE", "THE ARROW BRINGS YOU BACK AFTER DARK",
    "PLANT, WATER, HARVEST", "FOLLOW ITS PILLAR IN THE SKY", "WHAT YOUR PET ASKED FOR", "DEEP DOWN, IRON PICKAXE",
    "A BED HERE: YOU WAKE UP HERE", "100 BLOCKS THE WAY YOU FACE", "UP TO 8 LETTERS",
};

static int8_t  ideas[NPK], nideas, sel, ptop;      /* the ideas offered now; the cursor */
static int8_t  pet_for[NPK];                  /* PK_PHOTO: which pet */
static bool    rows_plan;                     /* the rows shown were the plan's (not the ideas) */

static bool has_farm(void)
{
    for (int i = 0; i < nedits; i++) {
        int b = edits[i].b;
        if (b == FARMLAND || b == CROP0 || b == CROP1 || b == CROP2) return true;
    }
    return inv_count(I_SEEDS) > 0 || inv_count(I_HOE) > 0;
}

static void spot_word(const char **w)          /* THE LAKE, MY SPOT: what the plan's spot looks like */
{
    *w = guide_look(M.plan_x, M.plan_y, M.plan_z);
}

static const char *compass(int dx, int dz)
{
    int ax = dx < 0 ? -dx : dx, az = dz < 0 ? -dz : dz;
    return ax >= az ? (dx > 0 ? "EAST" : "WEST") : (dz > 0 ? "SOUTH" : "NORTH");
}

bool plan_on(void) { return M.plan != PK_NONE && M.plan < NPK; }

/* The plan in a few words (40 chars). */
void plan_text(char *b, int n)
{
    const char *w;
    char nm[9];
    b[0] = 0;
    if (!plan_on()) return;
    spot_word(&w);
    switch (M.plan) {
    case PK_BUILD:   ui_fmt(b, n, "BUILD AT %s", w); break;
    case PK_DIG:     ui_fmt(b, n, "DIG DOWN AT %s", w); break;
    case PK_NIGHT:   ui_fmt(b, n, "BE AT %s AT NIGHT", w); break;
    case PK_FARM:    ui_fmt(b, n, "FINISH THE FARM"); break;
    case PK_LIGHT:   ui_fmt(b, n, "LIGHT THE NEXT LIGHT"); break;
    case PK_PHOTO:
        if (M.plan_pet < MAX_PETS && M.pets[M.plan_pet].type) { pet_name(&M.pets[M.plan_pet], nm); ui_fmt(b, n, "A PHOTO FOR %s", nm); }
        else ui_fmt(b, n, "A PHOTO FOR A PET");
        break;
    case PK_GEM:     ui_fmt(b, n, "FIND A SKY GEM"); break;
    case PK_HOME:    ui_fmt(b, n, "MAKE A HOME AT %s", w); break;
    case PK_EXPLORE: ui_fmt(b, n, "EXPLORE TO THE %s", compass(M.plan_x - ffloor(M.sx), M.plan_z - ffloor(M.sz))); break;
    default: {                                             /* my own words */
        int k = 0;
        for (int i = 0; i < 8 && k < n - 1; i++) if (M.plan_own[i]) b[k++] = M.plan_own[i];
        while (k && b[k - 1] == ' ') k--;
        b[k] = 0;
        if (!k) ui_fmt(b, n, "MY PLAN");
        break;
    }
    }
}

/* Where it is, if it has a spot (the next light's, for that plan). */
bool plan_spot(int *x, int *y, int *z)
{
    wonder_t w;
    if (!plan_on()) return false;
    if (M.plan == PK_LIGHT) { if (!wonders_next(&w)) return false; *x = w.x; *y = w.y; *z = w.z; return true; }
    if (M.plan == PK_PHOTO || M.plan == PK_GEM) return false;
    *x = M.plan_x; *y = M.plan_y; *z = M.plan_z;
    return true;
}

/* "120 BLOCKS AHEAD, LEFT", "RIGHT HERE", or how to do it (40 chars). */
void plan_where(char *b, int n)
{
    int x, y, z;
    if (!plan_spot(&x, &y, &z)) { ui_fmt(b, n, "%s", M.plan == PK_PHOTO ? "PAUSE > GOALS > PETS SAYS WHICH" : "DEEP DOWN, WITH AN IRON PICKAXE"); return; }
    float dx = (float)x + 0.5f - P.x, dz = (float)z + 0.5f - P.z, a = dx < 0 ? -dx : dx, c = dz < 0 ? -dz : dz;
    int d = (int)((a > c ? a + c * 0.4f : c + a * 0.4f) + 0.5f);
    if (d <= 3) ui_fmt(b, n, "RIGHT HERE");
    else ui_fmt(b, n, "%d BLOCKS %s", d, way_word(x, z));
}

static bool can(int k)
{
    int x, y, z;
    wonder_t w;
    switch (k) {
    case PK_FARM:    return has_farm();
    case PK_LIGHT:   return M.awake && wonders_next(&w);
    case PK_PHOTO:   return requests_open() > 0;
    case PK_GEM:     return !(M.goals >> G_GEM & 1);
    case PK_HOME:    return !guide_home(&x, &y, &z);
    default:         return true;
    }
}

static void build_ideas(void)
{
    nideas = 0;
    for (int k = PK_BUILD; k < NPK; k++) {
        if (!can(k)) continue;
        if (k == PK_PHOTO) {                                   /* one row per pet with an idea */
            for (int p = 0; p < MAX_PETS; p++)
                if (M.req[p].on && M.pets[p].type && nideas < NPK) { pet_for[nideas] = (int8_t)p; ideas[nideas++] = (int8_t)k; }
            continue;
        }
        pet_for[nideas] = -1;
        ideas[nideas++] = (int8_t)k;
    }
    if (sel >= nideas) sel = nideas ? nideas - 1 : 0;
}

static void set_plan(int k, int pet)
{
    int x = ffloor(P.x), y = ffloor(P.y + 0.1f), z = ffloor(P.z);
    M.plan = (uint8_t)k; M.plan_pet = (uint8_t)(pet < 0 ? 0 : pet);
    if (k == PK_EXPLORE) {                                     /* 100 blocks the way the player faces */
        x += (int)(fcos(P.yaw) * 100.0f); z += (int)(fsin(P.yaw) * 100.0f);
        if (x < -BORDER_XZ + 8) x = -BORDER_XZ + 8;
        if (x > BORDER_XZ - 8) x = BORDER_XZ - 8;
        if (z < -BORDER_XZ + 8) z = -BORDER_XZ + 8;
        if (z > BORDER_XZ - 8) z = BORDER_XZ - 8;
        y = height_at(x, z);
    }
    M.plan_x = (int16_t)x; M.plan_y = (uint8_t)(y < 0 ? 0 : y >= WH ? WH - 1 : y); M.plan_z = (int16_t)z;
    M.plans_set++; SES.plans++;
    tally_ev(TE_PLAN); trail(TK_PLAN, M.plan);
    sfx(SFX_OK);
}

void plan_own_words(const char *w8)                        /* from the letter entry (8, space padded) */
{
    for (int i = 0; i < 8; i++) if (w8[i] != ' ') { set_plan(PK_OWN, -1); memcpy(M.plan_own, w8, 8); return; }
}

/* DONE: the player's word. Hearts from the pets near, a chime, nothing else. */
void plan_done(void)
{
    char b[40];
    if (!plan_on()) return;
    plan_text(b, sizeof b);
    M.plan = PK_NONE;
    M.plans_done++; SES.plans_done++; trail(TK_PLAN_DONE, 0);
    for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type && mobs[i].pet) mobs[i].love = 60;
    sfx(SFX_GOAL);
    toast_now("YOU DID WHAT YOU PLANNED!", b);
    int k, x, z;
    if (guide_on(&k, &x, &z) && k == SP_PLAN) guide_off();
}

void plan_clear(void) { M.plan = PK_NONE; }

/* ---------- the PLAN tab ---------- */

enum { PR_PLAN, PR_DONE, PR_CHANGE, PR_GUIDE, NPR };

void plan_tab_open(void) { sel = ptop = 0; rows_plan = plan_on(); if (!rows_plan) build_ideas(); }

static int nrows(void) { int x, y, z; return rows_plan ? (plan_spot(&x, &y, &z) ? NPR : NPR - 1) : nideas; }

/* Returns true when the screen should close (the arrow was set). */
bool plan_tab_update(const input_t *in, int dy)
{
    if (rows_plan != plan_on()) { rows_plan = plan_on(); sel = ptop = 0; if (!rows_plan) build_ideas(); }
    int n = nrows();
    if (n) sel = (int8_t)((sel + dy + n) % n);
    if (sel < ptop) ptop = sel;
    if (sel >= ptop + 7) ptop = (int8_t)(sel - 6);
    if (dy || !(in->pressed & BTN_A) || !n) return false;
    if (!rows_plan) {
        int k = ideas[sel];
        if (k == PK_OWN) { sfx(SFX_OK); entry_open(E_PLAN_NAME, 0); return false; }
        set_plan(k, pet_for[sel]);
        char b[40];
        plan_text(b, sizeof b);
        toast("YOUR PLAN:", b);
        rows_plan = true; sel = ptop = 0;
        return false;
    }
    int x, y, z;
    switch (sel) {
    case PR_DONE:   plan_done(); return false;
    case PR_CHANGE: M.plan = PK_NONE; rows_plan = false; sel = ptop = 0; build_ideas(); sfx(SFX_CLICK); return false;
    case PR_GUIDE:
        if (plan_spot(&x, &y, &z)) {
            char b[40];
            plan_text(b, sizeof b);
            if (guide_to(SP_PLAN, 0, x, y, z)) { sfx(SFX_OK); toast_now("FOLLOW THE ARROW:", b); return true; }
            toast_now("YOU ARE THERE", b);
        }
        return false;
    default: sfx(SFX_CLICK); return false;
    }
}

void plan_tab_draw(uint16_t *fb, rect_t r)
{
    char t[40];
    const char *help = "";
    if (rows_plan != plan_on()) { rows_plan = plan_on(); sel = ptop = 0; if (!rows_plan) build_ideas(); }
    if (!rows_plan) {
        kit_text(fb, r.x + 8, r.y + 28, "NEXT I WANT TO...", K_TITLE);
        for (int k = 0; k < 7 && ptop + k < nideas; k++) {
            int i = ptop + k, y = r.y + 48 + k * 18, kind = ideas[i];
            bool on = i == sel;
            if (on) kit_row(fb, r.x + 6, y - 3, r.w - 12, 17);
            if (kind == PK_PHOTO && pet_for[i] >= 0) { char nm[9]; pet_name(&M.pets[pet_for[i]], nm); ui_fmt(t, sizeof t, "A PHOTO FOR %s", nm); }
            else ui_fmt(t, sizeof t, "%s", idea_text[kind]);
            kit_text(fb, r.x + 14, y, t, on ? K_TEXT : kind == PK_OWN ? K_TITLE : K_MUTED);
            if (on) help = idea_help[kind];
        }
        if (ptop > 0) kit_more(fb, r.x + r.w / 2 - 5, r.y + 42, true, K_MUTED);
        if (ptop + 7 < nideas) kit_more(fb, r.x + r.w / 2 - 5, r.y + 48 + 7 * 18 - 3, false, K_MUTED);
        kit_text_c(fb, r, r.y + 178, help, K_INFO);
        ui_fmt(t, sizeof t, "PLANS DONE: %u", M.plans_done);
        kit_text_c(fb, r, r.y + 158, t, K_TITLE);
        return;
    }
    plan_text(t, sizeof t);
    kit_text(fb, r.x + 8, r.y + 28, "MY PLAN:", K_TITLE);
    int n = nrows();
    for (int i = 0; i < n; i++) {
        int y = r.y + 48 + i * 18;
        bool on = i == sel;
        if (on) kit_row(fb, r.x + 6, y - 3, r.w - 12, 17);
        const char *s = i == PR_PLAN ? t : i == PR_DONE ? "DONE!" : i == PR_CHANGE ? "CHANGE IT" : "GUIDE ME THERE";
        kit_text(fb, r.x + 14, y, s, on ? K_TEXT : i == PR_PLAN ? K_TITLE : K_MUTED);
    }
    plan_where(t, sizeof t);
    kit_text_c(fb, r, r.y + 158, t, K_TITLE);
    help = sel == PR_PLAN ? "WHAT YOU WANTED TO DO NEXT" : sel == PR_DONE ? "YOUR WORD: NOTHING CHECKS IT" :
           sel == PR_CHANGE ? "PICK ANOTHER IDEA" : "THE ARROW POINTS TO ITS SPOT";
    kit_text_c(fb, r, r.y + 178, help, K_INFO);
}

uint32_t plan_sig(void)
{
    return (uint32_t)sel * 131u + (uint32_t)ptop * 17u + (uint32_t)nideas * 7u + (uint32_t)rows_plan + (uint32_t)M.plan * 1009u +
           (uint32_t)M.plans_done * 3u + (uint32_t)(int)P.x * 5u + (uint32_t)(int)P.z;
}

size_t plan_ram(void) { return sizeof ideas + sizeof pet_for + 4 + sizeof rows_plan; }
