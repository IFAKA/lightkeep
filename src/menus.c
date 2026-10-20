/*
 * menus.c - every screen that is not the game itself: title, world slots,
 * today's race, new world (with a world code), delete, settings, parents,
 * pause, goals, album, wardrobe, name ideas, letter entry (codes, names, PIN;
 * names complete from words.c, a keyboard types straight in),
 * the camera and photo wall (their input and bars are in photo.c),
 * inventory + crafting, death, the ending, the race result and the rest
 * screen of the play-time limit. The collection (album.c) used to be called the
 * album; the title's PHOTOS lists the worlds, each its own photo album.
 *
 * Menus are driven with the D-pad or the left stick (W/S on a keyboard),
 * A = OK, B or START = back. A screen is an opaque panel; while one is open
 * the world is paused and only the panel is redrawn when it changes.
 * menu_push remembers the screen below so that B returns to it.
 */
#define KIT_SCREEN                          /* RGB and raw drawing are off limits here: see UI.md */
#include "kit.h"

int scr = SC_TITLE;
static int cur, scroll, area, gx, gy, station, del_slot;
static bool bye_q2;                                       /* the goodbye card's second question is up */
static struct { int8_t scr, cur; } stack[8];
static int nst;
static slot_t hand;                        /* the stack carried by the inventory cursor */
static int hand_from = -1;
static slot_t trashed;                     /* the last thing trashed: Q on an empty slot brings it back */
static int8_t st_cur[3];                   /* each station's last recipe (the recipe, so one learned since does not move it) */
static meta_t slot_m[SVC_SLOTS];
static bool slot_ok[SVC_SLOTS];
static int shown[SVC_SLOTS], nshown;       /* saved worlds in list order */
static uint16_t gal_n[SVC_SLOTS];          /* the title's PHOTOS: each world's photos */
static int rep_t, rep_dir;
static void rename_open(int slot);
static int rename_slot = -1;              /* the world being renamed from CHOOSE A WORLD, else -1 */
static char new_name[8];                   /* the name of the world being made, space padded */
static int list[64], nlist;                /* recipes (or creative items) shown */
static char race_msg[32];                  /* the answer of "check a friend's time" */
static int wait_crops, wait_saplings;      /* growing in the world when the goodbye card opened */
static int gift_k;                         /* SC_GIFT: which gift */
enum { TAB_PLAN, TAB_KEEPS, TAB_LIGHTS, TAB_GOALS, TAB_PETS, NTAB };   /* the GOALS screen's tabs (KEEPER: the last two cut) */
#define NTAB_SHOWN 3
static int goal_tab = TAB_PLAN;           /* the screen remembers its tab; PLAN once every goal is done */
static int ngifts(void) { int n = 0; for (int k = 0; k < NWK; k++) n += has_gift(k); return n; }

static struct {                            /* letter entry */
    int8_t kind, arg, len, pos;
    char buf[10], msg[32];                 /* names: 0 = an empty slot (the letters are always first) */
    char ghost[9];                         /* names: the word the letters so far complete to, "" = none */
    int8_t alt, nalt;                      /* which completion is shown, of how many */
} E;

static struct { int8_t kind, arg, sel, top, first, rolls; } NP;   /* the name ideas (SC_NAMES) */


bool menu_shows_view(void) { return scr == SC_CAMERA || scr == SC_PHOTOS; }
bool menu_in_game(void) { return in_world && !menu_shows_view(); }

/* Only saved worlds are listed: the one played last first, the rest in order. */
static void refresh_slots(void)
{
    for (int i = 1; i < SVC_SLOTS; i++) slot_ok[i] = slot_info(i, &slot_m[i]);
    nshown = 0;
    int last = S.last_slot;
    if (last < 1 || last >= SVC_SLOTS || !slot_ok[last]) last = 0;
    else shown[nshown++] = last;
    for (int i = 1; i < SVC_SLOTS; i++) if (slot_ok[i] && i != last) shown[nshown++] = i;
}

/* A world's name: the one given, else WORLD n. out holds 9. */
static void world_label(int slot, char *out)
{
    int n = 0;
    for (int i = 0; i < 8; i++) if (S.wname[slot][i]) out[n++] = S.wname[slot][i];
    while (n && out[n - 1] == ' ') n--;
    while (n && out[0] == ' ') { memmove(out, out + 1, (size_t)--n); }
    out[n] = 0;
    if (!n) ui_fmt(out, 9, "WORLD %d", slot);
}

static bool title_cont(void) { return nshown && shown[0] == S.last_slot; }   /* the title offers CONTINUE */

static void refresh_gallery(void)
{
    refresh_slots();
    for (int k = 0; k < nshown; k++) gal_n[shown[k]] = (uint16_t)photos_in(shown[k]);
}

static int free_slot(void)
{
    for (int i = 1; i < SVC_SLOTS; i++) if (!slot_ok[i]) return i;
    return -1;
}

static int new_row(void) { return free_slot() > 0; }   /* the slots list shows NEW WORLD while a slot is free */

/* ---------- inventory lists ---------- */

static void build_list(void)
{
    nlist = 0;
    if (M.mode == MODE_CREATIVE) {
        for (int id = 1; id < NITEM && nlist < 64; id++)
            if ((items[id].kind == K_BLOCK && id != CHEST_OPEN && id != BEDROCK && id != LIGHT && id != GOLDLIGHT && id != LIT) || id == I_PICK3 ||
                id == I_SWORD3 || id == I_HOE || id == I_WATER_BUCKET || id == I_SEEDS || id == I_BREAD || id == I_APPLE)
                list[nlist++] = id;
        return;
    }
    for (int r = 0; r < nrecipes && nlist < 64; r++) {
        int st = recipes[r].station;
        if (!recipe_known(r)) continue;
        if ((station == ST_FURNACE) ? st == ST_FURNACE : st == ST_HAND || (station == ST_TABLE && st == ST_TABLE))
            list[nlist++] = r;
    }
}

/* ---------- opening and closing ---------- */

static int open_t;                         /* frames of a panel's entrance left (it comes up over MENU_IN frames, ease-out) */
#define MENU_IN 4
int menu_fade(void)
{
    static const uint8_t k[MENU_IN + 1] = {32, 30, 26, 18, 10};
    return k[open_t];
}

static bool unfold;                        /* a panel opened from play unfolds from its middle as it comes up */

static void enter(int s, int arg)
{
    unfold = scr == SC_PLAY && in_world;
    scr = s;
    cur = scroll = 0;
    open_t = MENU_IN;
    if (s == SC_SLOTS || s == SC_TITLE) refresh_slots();
    if (s == SC_GALLERY) refresh_gallery();
    if (s == SC_MODE || s == SC_DELETE) del_slot = arg;
    if (s == SC_MODE) { char d[9]; ui_fmt(d, sizeof d, "WORLD %d", arg); memset(new_name, ' ', 8); memcpy(new_name, d, strlen(d)); }
    if (s == SC_RACE) race_msg[0] = 0;
    if (s == SC_GIFT) gift_k = arg;
    if (s == SC_GOALS) {                                   /* every goal done: the player's plan is the first thing */
        if (goal_tab >= NTAB_SHOWN) goal_tab = TAB_PLAN;   /* KEEPER: the goal list and the pets' tab are cut */
        if (goal_tab == TAB_PLAN) plan_tab_open();
    }
    if (s == SC_BYE) bye_q2 = false;
    if (s == SC_BYE || s == SC_REST) { world_waiting(&wait_crops, &wait_saplings); toast_clear(); alloc_choose(wait_crops, wait_saplings); }
    if (s == SC_INV) {
        station = arg; area = 0; gx = P.sel; gy = 3;
        build_list();
        if (M.mode != MODE_CREATIVE) { cur = 0; for (int k = 0; k < nlist; k++) if (list[k] == st_cur[station]) cur = k; }
        scroll = cur / 9 > 2 ? cur / 9 - 2 : 0;
        if (!nlist) area = 1;
    }
}

void menu_open(int s, int arg) { nst = 0; enter(s, arg); }

void menu_push(int s, int arg)
{
    if (nst < 8) { stack[nst].scr = (int8_t)scr; stack[nst].cur = (int8_t)cur; nst++; }
    enter(s, arg);
}

static void put_hand_back(void)
{
    trashed = (slot_t){0, 0, 0};                            /* closed: what was trashed is gone */
    if (!hand.n) return;
    if (hand_from >= 0 && !P.inv[hand_from].n) P.inv[hand_from] = hand;
    else inv_put(P.inv, &hand);                             /* onto its own kind, else any empty slot */
    hand.n = 0; hand.id = 0; hand_from = -1;
}

/* Motion (milestone 8): a panel comes up over MENU_IN frames; one closing folds to its middle over MENU_OUT
   while play already runs; a tab wipes in from the side it is on. Nothing cuts. */
#define MENU_OUT 3
#define TAB_WIPE 3
static int leave_t, leave_scr, tab_t, tab_from, tab_dir;

static void close_menu(void)
{
    if (scr == SC_INV) put_hand_back();
    if (in_world && !menu_shows_view()) { leave_scr = scr; leave_t = MENU_OUT + 1; }   /* (ticked before it is first drawn) */
    scr = SC_PLAY;
    nst = 0;
}

void menu_tick(void)
{
    if (leave_t) leave_t--;
    if (tab_t) tab_t--;
    toast_hold(scr == SC_END);                             /* the beacon is the peak: nothing over it, the news waits */
}

rect_t menu_panel(void)
{
    if (scr != SC_PLAY) {
        rect_t r = menu_rect();
        if (!unfold || !open_t || menu_shows_view()) return r;
        int h = r.h * (MENU_IN + 1 - open_t) / (MENU_IN + 1);
        r.y = (int16_t)(r.y + (r.h - h) / 2); r.h = (int16_t)h;
        return r;
    }
    if (!leave_t) return (rect_t){0, 0, 0, 0};
    scr = leave_scr;
    rect_t r = menu_rect();
    scr = SC_PLAY;
    int h = r.h * leave_t / (MENU_OUT + 1);
    r.y = (int16_t)(r.y + (r.h - h) / 2); r.h = (int16_t)h;
    return r;
}

void menu_pop(void)
{
    if (scr == SC_INV) put_hand_back();
    if (!nst) { if (in_world) close_menu(); else enter(SC_TITLE, 0); return; }
    nst--;
    scr = stack[nst].scr;
    cur = stack[nst].cur;
    scroll = 0;
    open_t = MENU_IN;
    unfold = false;
    if (scr == SC_SLOTS) refresh_slots();
    if (scr == SC_GALLERY) refresh_gallery();              /* (some may have been deleted) */
}

static bool naming(void) { return E.kind == E_PET_NAME || E.kind == E_MARK_NAME || E.kind == E_WORLD_NAME || E.kind == E_PLAN_NAME; }
static int typed_n(void) { int n = 0; while (n < E.len && E.buf[n]) n++; return n; }   /* names: the letters so far */

/* Names: the grey letter the empty slot starts at: the completion's, else the likeliest after the last one. */
static char proposal(void)
{
    int n = typed_n();
    return E.ghost[0] ? E.ghost[n] : words_next(n ? E.buf[n - 1] : ' ');
}

static void entry_refresh(void)            /* names: what the letters so far complete to */
{
    int n = typed_n(), c = 0;
    E.ghost[0] = 0; E.nalt = 0;
    if (!naming() || n >= E.len) return;
    words_complete(E.kind, E.buf, n, E.alt, E.ghost, &c);
    if (c && E.alt >= c) { E.alt = 0; words_complete(E.kind, E.buf, n, 0, E.ghost, &c); }
    E.nalt = (int8_t)(c > 99 ? 99 : c);
}

void entry_open(int kind, int arg)
{
    memset(&E, 0, sizeof E);
    E.kind = (int8_t)kind; E.arg = (int8_t)arg;
    E.len = kind == E_WORLD_CODE ? 6 : kind == E_PET_NAME || kind == E_CHECK || kind == E_MARK_NAME || kind == E_WORLD_NAME || kind == E_PLAN_NAME ? 8 : 4;
    if (kind == E_WORLD_CODE) {
        if (chosen_seed) code_text(chosen_seed, 6, E.buf);
        else memcpy(E.buf, "AAAAAA", 6);
    }
    else if (kind == E_CHECK) memcpy(E.buf, "0000AAAA", 8);
    else if (!naming()) memcpy(E.buf, "0000", 4);  /* (a name starts empty: its ideas came first) */
    entry_refresh();
    menu_push(SC_ENTRY, 0);
}

/* D-pad or left stick, with key repeat. */
static void nav(const input_t *in, int *dx, int *dy)
{
    int x = 0, y = 0;
    if ((in->held & BTN_UP) || in->ly > 70) y = -1;
    if ((in->held & BTN_DOWN) || in->ly < -70) y = 1;
    if ((in->held & BTN_LEFT) || in->lx < -70) x = -1;
    if ((in->held & BTN_RIGHT) || in->lx > 70) x = 1;
    *dx = *dy = 0;
    int dir = x * 3 + y;
    if (!dir) { rep_dir = 0; }
    else if (dir != rep_dir) { rep_dir = dir; rep_t = 10; *dx = x; *dy = y; }
    else if (--rep_t <= 0) { rep_t = 4; *dx = x; *dy = y; }
    if (scr != SC_SLOTS && scr != SC_INV) {                  /* (there X and Y are RENAME and NEW; the recipes and the bag) */
        if (in->pressed & BTN_X) *dy = -1;                   /* mouse wheel scrolls lists */
        if (in->pressed & BTN_Y) *dy = 1;
    }
    if (*dx || *dy) sfx(SFX_CLICK);
}

/* ---------- list screens ---------- */

#define LIST_N 9
static char opt[LIST_N][32];
#define NINFO 7
static char info[NINFO][40];
static char foot[40];                       /* the keys of this list, always on its last line */
static tone_t info_col[NINFO];
enum { PA_RESUME, PA_GOALS, PA_PLACES, PA_ALBUM, PA_WARDROBE, PA_PHOTOS, PA_SETTINGS, PA_QUIT };
static int8_t pause_act[LIST_N];           /* what each pause row does (no camera in the race) */

static const uint8_t limit_steps[6] = {0, 30, 45, 60, 90, 120};

static void mmss(char *b, int n, uint32_t frames)
{
    unsigned s = frames / TARGET_FPS;
    ui_fmt(b, n, "%02u:%02u", s / 60 % 100, s % 60);
}

static int npets(void) { int n = 0; for (int p = 0; p < MAX_PETS; p++) n += M.pets[p].type != 0; return n; }

static int pet_of_row(int row)             /* wardrobe rows 1.. are the pets */
{
    for (int p = 0; p < MAX_PETS; p++) if (M.pets[p].type && --row == 0) return p;
    return -1;
}

static const char *plural(unsigned n) { return n == 1 ? "" : "S"; }

/* The goodbye card: up to 3 things done since the world was opened (white), then what waits
   for next time (gold). Ends on a high note, and gives a reason to come back that is not a
   loss: nothing withers while you are away. Returns the next free info line. */
static int day_card(int k)
{
    char nm[9];
    int k0 = k;
    #define LINE_IF(cond, ...) if ((cond) && k < k0 + 3) { info_col[k] = K_TEXT; ui_fmt(info[k++], 40, __VA_ARGS__); }
    if (SES.tamed >= 0 && M.pets[SES.tamed].type) pet_name(&M.pets[SES.tamed], nm);
    LINE_IF(SES.tamed >= 0 && M.pets[SES.tamed].type, "NEW PET: %s", nm);
    LINE_IF(SES.lit, "YOU LIT %u OLD LIGHT%s", SES.lit, plural(SES.lit));
    LINE_IF(SES.star_found, "YOU FOUND THE FALLEN STAR");
    LINE_IF(SES.gift_found, "YOU FOUND A PRESENT");
    LINE_IF(SES.travels, "YOU TRAVELLED BY LIGHT %u TIME%s", SES.travels, plural(SES.travels));
    LINE_IF(SES.asked, "%u PHOTO%s YOUR PETS LOVED", SES.asked, plural(SES.asked));
    LINE_IF(SES.finds, "%u NEW FIND%s (%d/%d)", SES.finds, plural(SES.finds), album_count(), nalbum);
    int d = SES.dressed;
    if (d >= 0 && M.pets[d].type) pet_name(&M.pets[d], nm);
    LINE_IF(d >= 0 && M.pets[d].type && M.pets[d].hat, "%s WORE THE %s", nm, hat_name[M.pets[d].hat]);
    LINE_IF(SES.seeds, "YOU PLANTED %u SEED%s", SES.seeds, plural(SES.seeds));
    LINE_IF(SES.saplings, "YOU PLANTED %u SAPLING%s", SES.saplings, plural(SES.saplings));
    LINE_IF(SES.photos, "%u PHOTO%s TAKEN", SES.photos, plural(SES.photos));
    LINE_IF(SES.kills, "%u GLOOM%s DEFEATED", SES.kills, plural(SES.kills));
    LINE_IF(SES.placed, "YOU BUILT WITH %u BLOCK%s", SES.placed, plural(SES.placed));
    LINE_IF(SES.mined, "YOU MINED %u BLOCK%s", SES.mined, plural(SES.mined));
    LINE_IF(k == k0, "A QUIET VISIT TO YOUR WORLD");
    #undef LINE_IF
    if (cur_slot <= 0) return k;                       /* the race world is not kept */
    wonder_t nw;
    int gx, gy, gz;
    info_col[k] = K_TITLE;
    char lead[40];
    alloc_card_line(lead, sizeof lead);
    if (plan_on()) { char pt[40]; plan_text(pt, sizeof pt); ui_fmt(info[k++], 40, "NEXT TIME: %s", pt); }   /* the player's own word first */
    else if (lead[0]) ui_fmt(info[k++], 40, "%s", lead);   /* then the driver the allocator leads with */
    else if (M.star_on) ui_fmt(info[k++], 40, "A FALLEN STAR WAITS TO BE FOUND");
    else if (sky_gift_where(&gx, &gy, &gz)) ui_fmt(info[k++], 40, "A PRESENT WAITS TO BE FOUND");
    else if (wait_crops) ui_fmt(info[k++], 40, "TOMORROW YOUR WHEAT IS RIPE!");
    else if (wait_saplings) ui_fmt(info[k++], 40, wait_saplings > 1 ? "TOMORROW: NEW TREES!" : "TOMORROW: A NEW TREE!");
    else if (requests_open()) { for (int p = 0; p < MAX_PETS; p++) if (M.req[p].on) { request_text(p, info[k++], 40); break; } }
    else if (wonders_next(&nw)) ui_fmt(info[k++], 40, "THE NEXT LIGHT: A %s", wonder_name[nw.kind]);
    else ui_fmt(info[k++], 40, "YOUR WORLD WILL BE WAITING");
    return k;
}

static int build_options(const char **title)
{
    int n = 0;
    char t[16];
    for (int i = 0; i < NINFO; i++) { info[i][0] = 0; info_col[i] = K_MUTED; }
    foot[0] = 0;
    switch (scr) {
    case SC_TITLE:
        *title = "";
        if (title_cont()) { char w[9]; world_label(shown[0], w); ui_fmt(opt[n++], 32, "CONTINUE: %s", w); }
        ui_fmt(opt[n++], 32, "PLAY");
        ui_fmt(opt[n++], 32, "PHOTOS");
        ui_fmt(opt[n++], 32, "SETTINGS");
        if (S.limit_min) {
            uint32_t lim = S.limit_min * 60u + S.bonus_secs, used = S.play_day == svc_today() ? S.play_secs : 0;
            ui_fmt(info[0], 40, "PLAY TIME LEFT: %u MIN", used >= lim ? 0u : (lim - used + 59) / 60);
        }
        break;
    case SC_SLOTS:
        *title = "CHOOSE A WORLD";
        for (int k = 0; k < nshown; k++) {
            int i = shown[k];
            char w[9];
            world_label(i, w);
            ui_fmt(opt[n++], 32, "%s", w);
        }
        if (new_row()) ui_fmt(opt[n++], 32, "NEW WORLD");      /* a row, not only Y: with no world yet the cursor starts on it */
        ui_fmt(opt[n++], 32, "BACK");
        if (cur < nshown) ui_fmt(info[0], 40, "DAY %u %s", slot_m[shown[cur]].day, slot_m[shown[cur]].mode == MODE_CREATIVE ? "CREATIVE" : "SURVIVAL");
        else if (cur == nshown && new_row()) ui_fmt(info[0], 40, "YOUR OWN WORLD, KEPT");
        else if (cur == nshown + new_row()) ui_fmt(info[0], 40, "A NEW RACE EVERY DAY");
        if (cur < nshown) ui_fmt(foot, sizeof foot, HINT("X: RENAME  SELECT: DELETE", "X: RENAME  E: DELETE"));
        else if (!new_row()) ui_fmt(foot, sizeof foot, "FULL: DELETE A WORLD FIRST");
        break;
    case SC_RACE:
        *title = "TODAY'S RACE";
        ui_fmt(opt[n++], 32, "START THE RACE");
        ui_fmt(opt[n++], 32, "CHECK A FRIEND'S TIME");
        ui_fmt(opt[n++], 32, "BACK");
        ui_fmt(info[0], 40, "SAME WORLD FOR EVERYONE");
        ui_fmt(info[1], 40, "RACE TO AN IRON PICKAXE");
        if (race_msg[0]) ui_fmt(info[2], 40, "%s", race_msg);
        else if (S.best_day && S.best_day == svc_today()) {
            char c[8];
            mmss(t, sizeof t, S.best_frames);
            code_text(race_code(S.best_day, S.best_frames / TARGET_FPS), 4, c);
            ui_fmt(info[2], 40, "BEST %s  CODE %s", t, c);
        }
        break;
    case SC_MODE:
        *title = "NEW WORLD";
        ui_fmt(opt[n++], 32, "SURVIVAL");
        ui_fmt(opt[n++], 32, "CREATIVE");
        {
            char w[9]; int k = 0;
            for (int i = 0; i < 8; i++) w[k++] = new_name[i];
            while (k && w[k - 1] == ' ') k--;
            w[k] = 0;
            ui_fmt(opt[n++], 32, "NAME: %s", k ? w : "WORLD");
        }
        if (chosen_seed) { code_text(chosen_seed, 6, t); ui_fmt(opt[n++], 32, "WORLD CODE: %s", t); }
        else ui_fmt(opt[n++], 32, "WORLD CODE: RANDOM");
        ui_fmt(opt[n++], 32, "BACK");
        ui_fmt(info[0], 40, cur == 0 ? "GATHER, CRAFT, SURVIVE" : cur == 1 ? "BUILD ANYTHING, FLY" :
                            cur == 2 ? "WHAT THE WORLD IS CALLED" : cur == 3 ? "SAME CODE = SAME WORLD" : "");
        break;
    case SC_DELETE:
        *title = "DELETE THIS WORLD?";
        ui_fmt(opt[n++], 32, "NO");
        { char w[9]; world_label(del_slot, w); ui_fmt(opt[n++], 32, "YES, DELETE %s", w); }
        ui_fmt(info[0], 40, "THIS CANNOT BE UNDONE");
        break;
    case SC_SETTINGS:
        *title = "SETTINGS";
        ui_fmt(opt[n++], 32, "MUSIC: %s", audio_level_name(S.music));
        ui_fmt(opt[n++], 32, "SOUND: %s", audio_level_name(S.sound));
        ui_fmt(opt[n++], 32, "MONSTERS: %s", S.nights == NIGHTS_GENTLE ? "GENTLE" : S.nights == NIGHTS_NORMAL ? "NORMAL" : "OFF");
        ui_fmt(opt[n++], 32, "TITLE VIEW: %s", S.still_title ? "STILL" : "MOVING");
        ui_fmt(opt[n++], 32, "VIEW MOTION: %s", S.motion ? "CALM" : "FULL");
        ui_fmt(opt[n++], 32, "SEASONS: %s", S.seasons == SEASONS_NORTH ? "NORTH" : S.seasons == SEASONS_SOUTH ? "SOUTH" : "OFF");
        ui_fmt(opt[n++], 32, "PARENTS");
        ui_fmt(opt[n++], 32, "BACK");
        if (cur == 2) ui_fmt(info[0], 40, S.nights == NIGHTS_GENTLE ? "FEWER, WEAKER GLOOMS" :
                                          S.nights == NIGHTS_NORMAL ? "THE FULL SPOOKY NIGHT" : "PEACEFUL NIGHTS");
        if (cur == 3) ui_fmt(info[0], 40, S.still_title ? "ONE PICTURE: SAVES BATTERY" : "YOUR LAST WORLD, FILMED");
        if (cur == 4) ui_fmt(info[0], 40, S.motion ? "NO SWAY: EASIER ON SOME EYES" : "THE STEP'S BOB AND SWAY");
        if (cur == 5) ui_fmt(info[0], 40, S.seasons == SEASONS_OFF ? "ALWAYS SUMMER" : "NOW %s (%s OF THE WORLD)", season_name[season_now()],
                                          S.seasons == SEASONS_NORTH ? "THE NORTH" : "THE SOUTH");
        if (cur == 6) ui_fmt(info[0], 40, S.pin ? "NEEDS THE PARENT PIN" : "PLAY TIME LIMIT, PIN");
        break;
    case SC_PARENT:
        *title = "PARENTS";
        if (S.limit_min) ui_fmt(opt[n++], 32, "DAILY PLAY: %u MIN", S.limit_min);
        else ui_fmt(opt[n++], 32, "DAILY PLAY: NO LIMIT");
        ui_fmt(opt[n++], 32, "ON DEATH: %s", S.keep_items ? "KEEP ITEMS" : "GRAVE");
        ui_fmt(opt[n++], 32, S.pin ? "CHANGE THE PIN" : "SET A PIN");
        ui_fmt(opt[n++], 32, "BACK");
        ui_fmt(info[0], 40, "PLAYED TODAY: %u MIN", (S.play_day == svc_today() ? S.play_secs : 0) / 60);
        ui_fmt(info[1], 40, cur != 1 ? "AT THE LIMIT IT SAVES" : S.keep_items ? "NOTHING IS LOST" : "WHAT YOU CARRY WAITS");
        ui_fmt(info[2], 40, cur != 1 ? "AND RESTS UNTIL TOMORROW" : S.keep_items ? "WHEN YOU DIE" : "IN A GRAVE WHERE YOU FELL");
        if (!S.pin) ui_fmt(info[3], 40, "SET A PIN TO LOCK THIS");
        break;
    case SC_PAUSE:
        *title = "PAUSED";
        pause_act[n] = PA_RESUME; ui_fmt(opt[n++], 32, "RESUME");
        if (M.mode != MODE_CREATIVE) { pause_act[n] = PA_GOALS; ui_fmt(opt[n++], 32, "PLAN"); }   /* the plan and the lights (no lists) */
        pause_act[n] = PA_PLACES; ui_fmt(opt[n++], 32, "PLACES");
        if (cur_slot > 0) {                /* photos live in the world's save */
            pause_act[n] = PA_PHOTOS;      /* one row for the camera and the photos: none yet opens the camera */
            if (photos_count()) ui_fmt(opt[n++], 32, "PHOTOS  %d", photos_count());
            else ui_fmt(opt[n++], 32, "CAMERA");
        }
        pause_act[n] = PA_SETTINGS; ui_fmt(opt[n++], 32, "SETTINGS");
        pause_act[n] = PA_QUIT; ui_fmt(opt[n++], 32, cur_slot > 0 ? "SAVE AND QUIT" : "QUIT");
        ui_fmt(info[0], 40, "DAY %u - %s - %s", M.day, M.mode == MODE_DAILY ? "RACE" :
                 M.mode == MODE_CREATIVE ? "CREATIVE" : "SURVIVAL", season_name[season_now()]);
        if (M.mode != MODE_DAILY) { code_text(M.seed, 6, t); ui_fmt(info[1], 40, "WORLD CODE: %s", t); }
        break;
    case SC_WARDROBE:
        *title = "WARDROBE";
        ui_fmt(opt[n++], 32, "YOU");
        for (int p = 0; p < MAX_PETS; p++)
            if (M.pets[p].type) pet_name(&M.pets[p], opt[n++]);
        ui_fmt(opt[n++], 32, "BACK");
        break;
    case SC_DEAD:
        *title = "YOU DIED";
        ui_fmt(opt[n++], 32, "RESPAWN");
        ui_fmt(info[0], 40, "%s", death_line(0));
        ui_fmt(info[1], 40, "%s", death_line(1));
        ui_fmt(info[2], 40, "%s", death_line(2));
        break;
    case SC_END:
        *title = "THE BEACON IS LIT!";
        ui_fmt(opt[n++], 32, "KEEP PLAYING");
        info_col[0] = K_TEXT;
        ui_fmt(info[0], 40, "YOUR HOME SHINES IN THE SKY");
        ui_fmt(info[1], 40, "DAYS: %u  MINED: %u  GLOOMS: %u", M.day, M.mined, M.kills);
        ui_fmt(info[2], 40, "OLD LIGHTS LIT: %u  GIFTS: %d/%d", M.lit, ngifts(), NWK);
        info_col[3] = K_INFO;
        if (ngifts() < NWK) ui_fmt(info[3], 40, "THE OLD LIGHTS HOLD MORE GIFTS");
        else ui_fmt(info[3], 40, "EVERY GIFT IS YOURS. A LEGEND!");
        break;
    case SC_GIFT: {
        *title = "A GIFT FROM THE LIGHT!";
        ui_fmt(opt[n++], 32, "OK");
        info_col[0] = K_TITLE; ui_fmt(info[0], 40, "%s", gift_name[gift_k]);
        info_col[1] = K_TEXT;  ui_fmt(info[1], 40, "%s", gift_how[gift_k][0]);
        info_col[2] = K_TEXT;  ui_fmt(info[2], 40, "%s", gift_how[gift_k][1]);
        ui_fmt(info[3], 40, "LIGHTS LIT: %u   GIFTS: %d/%d", M.lit, ngifts(), NWK);
        char nx[40];
        wonders_next_text(nx, sizeof nx);
        info_col[4] = K_INFO;
        if (ngifts() == NWK) ui_fmt(info[4], 40, "ALL SEVEN GIFTS: YOU DID IT!");
        else if (nx[0]) ui_fmt(info[4], 40, "NEXT: %s", nx);
        break;
    }
    case SC_DAILY: {
        *title = "RACE DONE!";
        char c[8];
        ui_fmt(opt[n++], 32, "BACK TO TITLE");
        mmss(t, sizeof t, M.frames);
        ui_fmt(info[0], 40, "IRON PICKAXE IN %s", t);
        code_text(race_code(M.daily_day, M.frames / TARGET_FPS), 4, c);
        ui_fmt(info[1], 40, "PROOF CODE: %s", c);
        mmss(t, sizeof t, S.best_frames);
        ui_fmt(info[2], 40, "TODAY'S BEST: %s", t);
        ui_fmt(info[3], 40, "SHOW YOUR FRIENDS!");
        break;
    }
    case SC_REST: {
        *title = "TIME TO REST!";
        ui_fmt(opt[n++], 32, "OK");
        if (S.pin) ui_fmt(opt[n++], 32, "PARENT: 30 MORE MIN");
        int k = in_world ? day_card(0) : 0;
        ui_fmt(info[k++], 40, cur_slot > 0 || !in_world ? "YOUR WORLD IS SAVED" : "GOOD RACE!");
        ui_fmt(info[k], 40, "SEE YOU TOMORROW!");
        break;
    }
    case SC_TRAVEL: {
        *title = "TRAVEL BY LIGHT";
        char nm[24], wh[24];
        int nh = travel_hubs();
        for (int k = 0; k < nh && n < LIST_N - 1; k++) {
            travel_hub_text(k, nm, wh, sizeof nm);
            ui_fmt(opt[n++], 32, "%s  %s", nm, wh);
        }
        ui_fmt(opt[n++], 32, "STAY HERE");
        ui_fmt(info[0], 40, "THE LIGHTS YOU LIT ARE JOINED");
        ui_fmt(info[1], 40, "YOUR PETS COME ALONG");
        break;
    }
    case SC_BYE:
        if (bye_q2) {                                  /* a visit with a hit, a death or TOO HARD: whose fault, by the player */
            *title = "STRUGGLED BECAUSE OF:";
            ui_fmt(opt[n++], 32, "OK");                /* then the answers, in DS_ order */
            ui_fmt(opt[n++], 32, "MY CHOICES");
            ui_fmt(opt[n++], 32, "UNFAIR OR RANDOM");
            ui_fmt(info[0], 40, "WHAT HURT YOU TODAY?");
            ui_fmt(info[1], 40, "(OR JUST OK)");
            break;
        }
        *title = "TODAY IN YOUR WORLD";
        ui_fmt(opt[n++], 32, "OK");                    /* then the answers, in DW_ order: the diary keeps the one picked */
        ui_fmt(opt[n++], 32, "IT'S LATE");
        ui_fmt(opt[n++], 32, "I DID WHAT I WANTED");
        ui_fmt(opt[n++], 32, "NOTHING NEW TO DO");
        ui_fmt(opt[n++], 32, "IT WAS TOO HARD");
        {
            int k = day_card(0);
            ui_fmt(info[k++], 40, "WORLD SAVED. SEE YOU!");
            ui_fmt(info[k], 40, "ANY REASON? (OR JUST OK)");
        }
        break;
    default: *title = ""; break;
    }
    return n;
}

static int ninfo(void) { int k = 0; while (k < NINFO && info[k][0]) k++; return k; }
const char *menu_info(int k) { return k >= 0 && k < NINFO ? info[k] : ""; }   /* a list screen's info line, as last built (tests) */

static bool on_title(void) { return !in_world && scr != SC_PHOTOS; }   /* (the title's PHOTOS: a photo, full screen) */

static rect_t list_rect(void)
{
    const char *t;
    int n = build_options(&t), ni = ninfo();
    int h = 10 + (foot[0] ? 16 : 0) + (t[0] ? LINE + 2 : 0) + ni * 16 + (ni ? 4 : 0) + n * LINE + 4;
    int y = on_title() ? 80 : (SCREEN_H - h) / 2;
    if (y + h > SCREEN_H - 2) y = SCREEN_H - 2 - h;
    return (rect_t){12, (int16_t)y, 296, (int16_t)h};
}

static void cycle_hat(uint8_t *h, int dir)
{
    for (int k = 0; k < NHAT; k++) {
        *h = (uint8_t)((*h + NHAT + (dir < 0 ? -1 : 1)) % NHAT);
        if (hat_unlocked(*h)) return;
    }
}

static void wardrobe_change(int row, int dir)
{
    if (row == 0) { cycle_hat(&S.hat, dir); settings_save(); }
    else { int p = pet_of_row(row); if (p >= 0) { cycle_hat(&M.pets[p].hat, dir); SES.dressed = (int8_t)p; } }
    sfx(SFX_CLICK);
}

static void new_world(void) { chosen_seed = 0; menu_push(SC_MODE, free_slot()); }


static void list_select(int i)
{
    sfx(SFX_OK);
    switch (scr) {
    case SC_TITLE:
        if (title_cont()) {                                /* the world played last, in one press */
            if (i == 0) { if (play_time_up()) menu_open(SC_REST, 0); else start_world(shown[0], -1); break; }
            i--;
        }
        if (i == 0) { if (play_time_up()) menu_open(SC_REST, 0); else menu_push(SC_SLOTS, 0); }
        if (i == 1) menu_push(SC_GALLERY, 0);
        if (i == 2) menu_push(SC_SETTINGS, 0);
        break;
    case SC_SLOTS:
        if (i < nshown) start_world(shown[i], -1);
        if (i == nshown && new_row()) new_world();
        if (i == nshown + new_row()) menu_pop();
        break;
    case SC_RACE:
        if (i == 0) start_world(-1, MODE_DAILY);
        if (i == 1) entry_open(E_CHECK, 0);
        if (i == 2) menu_pop();
        break;
    case SC_MODE:
        if (i < 2) {
            memcpy(S.wname[del_slot], new_name, 8);
            settings_save();
            start_world(del_slot, i == 0 ? MODE_SURVIVAL : MODE_CREATIVE);
        }
        if (i == 2) names_open(E_WORLD_NAME, 0);
        if (i == 3) entry_open(E_WORLD_CODE, 0);
        if (i == 4) menu_pop();
        break;
    case SC_DELETE:
        if (i == 1) { save_erase(del_slot); photos_erase(del_slot); memset(S.wname[del_slot], 0, 8); settings_save(); }
        menu_pop();
        break;
    case SC_SETTINGS:
        if (i == 0) S.music = audio_level_next(S.music);
        if (i == 1) { S.sound = audio_level_next(S.sound); sfx(SFX_OK); }
        if (i == 2) S.nights = (uint8_t)((S.nights + 1) % 3);
        if (i == 3) S.still_title = !S.still_title;
        if (i == 4) S.motion = !S.motion;
        if (i == 5) S.seasons = (uint8_t)((S.seasons + 1) % 3);
        if (i < 6) settings_save();
        if (i == 6) { if (S.pin) entry_open(E_PIN_UNLOCK, 0); else menu_push(SC_PARENT, 0); }
        if (i == 7) menu_pop();
        break;
    case SC_PARENT:
        if (i == 0) {
            int k = 0;
            while (k < 5 && limit_steps[k] != S.limit_min) k++;
            S.limit_min = limit_steps[(k + 1) % 6];
            settings_save();
        }
        if (i == 1) { S.keep_items = !S.keep_items; settings_save(); }
        if (i == 2) entry_open(E_PIN_NEW, 0);
        if (i == 3) menu_pop();
        break;
    case SC_PAUSE:
        switch (pause_act[i]) {
        case PA_RESUME: close_menu(); break;
        case PA_GOALS: menu_push(SC_GOALS, 0); break;
        case PA_PLACES: places_open(); break;
        case PA_ALBUM: menu_push(SC_ALBUM, 0); break;
        case PA_WARDROBE: menu_push(SC_WARDROBE, 0); break;
        case PA_PHOTOS: if (photos_count()) photos_open(); else camera_open(); break;
        case PA_SETTINGS: menu_push(SC_SETTINGS, 0); break;
        case PA_QUIT:
            if (cur_slot > 0) { save_world(cur_slot); diary_end(DE_QUIT); menu_open(SC_BYE, 0); }
            else quit_to_title();
            break;
        }
        break;
    case SC_WARDROBE:
        if (i == npets() + 1) menu_pop();
        else wardrobe_change(i, 1);
        break;
    case SC_DEAD: respawn(); break;
    case SC_END: close_menu(); break;
    case SC_GIFT:
        close_menu();
        if (ngifts() == NWK) toast("ALL SEVEN GIFTS!", "THE GOLDEN LIGHTS STILL WAIT");
        if (gift_k == GF_OWL && SES.tamed >= 0 && M.pets[SES.tamed].type == MOB_OWL) names_open(E_PET_NAME, SES.tamed);   /* name it */
        break;
    case SC_TRAVEL:
        if (i < travel_hubs() && i < LIST_N - 1) { close_menu(); travel_go(i); }
        else close_menu();
        break;
    case SC_BYE:                                       /* row i is the answer: 0 OK (none), then DW_LATE.. (DS_ on the second) */
        if (bye_q2) { diary_struggle(i); quit_to_title(); break; }
        diary_why(i);
        if (i && diary_struggled()) {                  /* (OK is a quick goodbye: no second card) */ bye_q2 = true; cur = scroll = 0; open_t = MENU_IN; }
        else quit_to_title();
        break;
    case SC_DAILY: quit_to_title(); break;
    case SC_REST:
        if (i == 0) { if (in_world) quit_to_title(); else menu_open(SC_TITLE, 0); }
        if (i == 1) entry_open(E_PIN_BONUS, 0);
        break;
    }
}

static void list_back(void)
{
    sfx(SFX_BACK);
    switch (scr) {
    case SC_SLOTS: case SC_RACE: case SC_MODE: case SC_DELETE: case SC_SETTINGS: case SC_PARENT:
    case SC_WARDROBE:
        menu_pop();
        break;
    case SC_PAUSE: case SC_GIFT: case SC_TRAVEL: close_menu(); break;
    case SC_BYE: quit_to_title(); break;
    default: break;
    }
}

/* ---------- letter entry ---------- */

static const char *entry_chars(int pos)
{
    static const char digits[] = "0123456789", letters[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ", named[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    if (E.kind == E_WORLD_NAME || E.kind == E_PLAN_NAME) return named;
    if (E.kind == E_WORLD_CODE) return code_chars;
    if (E.kind == E_PET_NAME || E.kind == E_MARK_NAME) return letters;
    if (E.kind == E_CHECK) return pos < 4 ? digits : code_chars;
    return digits;
}

static int pin_value(void) { return (E.buf[0] - '0') * 1000 + (E.buf[1] - '0') * 100 + (E.buf[2] - '0') * 10 + (E.buf[3] - '0'); }

static void names_take(const char *nm8);

static void entry_done(void)
{
    uint32_t v;
    bool blank = true;
    if (naming()) for (int i = 0; i < 8; i++) { if (!E.buf[i]) E.buf[i] = ' '; blank &= E.buf[i] == ' '; }
    switch (E.kind) {
    case E_WORLD_CODE:
        if (code_parse(E.buf, 6, &v)) chosen_seed = v ? v : 1;
        menu_pop();
        break;
    case E_PET_NAME: case E_WORLD_NAME:   /* back to the ideas; a name typed: taken (all spaces: still to choose) */
        menu_pop();
        if (!blank) { names_take(E.buf); return; }
        break;
    case E_PIN_UNLOCK: case E_PIN_BONUS:
        if (pin_value() + 1 != S.pin) { ui_fmt(E.msg, sizeof E.msg, "WRONG PIN"); sfx(SFX_NO); return; }
        if (E.kind == E_PIN_UNLOCK) { menu_pop(); menu_push(SC_PARENT, 0); return; }
        S.bonus_secs += 30 * 60;
        settings_save();
        diary_resume();
        if (in_world) close_menu(); else menu_open(SC_TITLE, 0);
        break;
    case E_PIN_NEW:
        S.pin = (uint16_t)(pin_value() + 1);
        settings_save();
        menu_pop();
        break;
    case E_CHECK: {
        unsigned secs = (unsigned)((E.buf[0] - '0') * 600 + (E.buf[1] - '0') * 60 + (E.buf[2] - '0') * 10 + (E.buf[3] - '0'));
        uint32_t today = svc_today();
        bool ok = false;
        if (code_parse(E.buf + 4, 4, &v))              /* a time shared today still checks for RACE_GRACE more days */
            for (uint32_t d = 0; d <= RACE_GRACE && d <= today; d++)
                ok |= v == race_code(today - d, secs);
        menu_pop();
        ui_fmt(race_msg, sizeof race_msg, ok ? "%02u:%02u IS REAL!" : "CHECK THE CODE AND TIME", secs / 60, secs % 60);
        break;
    }
    case E_MARK_NAME:                      /* back to PLACES, which saves the mark (all spaces: its names again) */
        menu_pop();
        guide_mark_named(E.buf);
        break;
    case E_PLAN_NAME:                      /* back to the PLAN tab: the words are the plan (all spaces: nothing) */
        menu_pop();
        plan_own_words(E.buf);
        break;
    }
    sfx(SFX_OK);
}

/* A name's letters always come first: the cursor goes at most to the empty slot after them. */
static void entry_clamp(void)
{
    int top = naming() && typed_n() < E.len ? typed_n() : E.len - 1;
    if (E.pos > top) E.pos = top;
    if (E.pos < 0) E.pos = 0;
}

static void entry_follow(const char *w)    /* names: other letters: keep showing w while it still fits, else the best word */
{
    int a = w[0] ? words_rank(E.kind, E.buf, typed_n(), w) : -1;
    E.alt = (int8_t)(a > 0 ? a : 0);
    entry_refresh();
}

/* Up / down roll the slot's letter (an empty one from the grey letter), A takes the
   grey letter and goes on, a keyboard types straight in. Names: R takes the whole grey
   word, L shows another, B erases. SELECT (keyboard Esc) leaves, START is done. */
static void entry_update(const input_t *in, int dx, int dy)
{
    const char *cs = entry_chars(E.pos);
    int n = 0, k = 0;
    char was[sizeof E.buf], word[sizeof E.ghost];
    memcpy(was, E.buf, sizeof was);
    memcpy(word, E.ghost, sizeof word);
    char c = naming() && E.pos >= typed_n() ? proposal() : E.buf[E.pos], t = in->text;
    while (cs[n]) n++;
    while (k < n && cs[k] != c) k++;
    for (int i = 0; t && i <= n; i++) if (i == n) t = 0; else if (cs[i] == t) break;   /* only what this slot takes */
    if (t || dy) {
        E.buf[E.pos] = t ? t : cs[(k + n - dy) % n];
        E.msg[0] = 0;
        if (t) { sfx(SFX_CLICK); if (E.pos < E.len - 1) E.pos++; }
    }
    E.pos = (int8_t)(E.pos + dx);
    entry_clamp();
    if (in->pressed & BTN_SELECT) { menu_pop(); return; }
    if (in->pressed & BTN_START) { entry_done(); return; }
    if (in->pressed & BTN_A) {
        if (naming() && E.pos >= typed_n()) E.buf[E.pos] = proposal();
        if (E.pos == E.len - 1) { entry_done(); return; }
        E.pos++;
    }
    if (naming()) {
        if ((in->pressed & BTN_R) && E.ghost[0]) {              /* the whole word */
            E.pos = (int8_t)strlen(E.ghost);
            memcpy(E.buf, E.ghost, (size_t)E.pos);
            sfx(SFX_OK);
        }
        if (in->pressed & BTN_B) {                               /* erase: the letter shown, else the one before */
            int end = typed_n(), at = E.pos < end ? E.pos : E.pos - 1;
            if (!end) { menu_pop(); return; }
            memmove(E.buf + at, E.buf + at + 1, (size_t)(E.len - at - 1));
            E.buf[E.len - 1] = 0;
            E.pos = (int8_t)at;
        }
        if (memcmp(was, E.buf, sizeof was)) entry_follow(word);
        else if ((in->pressed & BTN_L) && E.nalt > 1) { E.alt++; entry_refresh(); sfx(SFX_CLICK); }
    }
    else if (in->pressed & BTN_B) { if (E.pos > 0) E.pos--; else { menu_pop(); return; } }
    entry_clamp();
}

#define ENTRY_R ((rect_t){12, 36, 296, 168})

static void draw_entry(uint16_t *fb)
{
    rect_t r = ENTRY_R;
    kit_panel(fb, r);
    static const char *const head[] = {"WORLD CODE", "NAME YOUR PET", "PARENT PIN", "NEW PARENT PIN",
                                       "FRIEND'S TIME + CODE", "PARENT PIN", "NAME THIS SPOT", "NAME YOUR WORLD", "MY PLAN, IN MY WORDS"};
    kit_text_c(fb, r, r.y + 8, head[E.kind], K_TITLE);
    if (E.kind == E_PET_NAME) {
        int t = M.pets[E.arg].type;
        draw_creature(fb, r.x + (r.w - (t == MOB_BOAR ? 48 : 32)) / 2, r.y + (t == MOB_BOAR ? 42 : 38), 4, t, M.pets[E.arg].hat, false);
    }
    else if (E.kind == E_CHECK) kit_text_c(fb, r, r.y + 40, "MIN SEC   CODE", K_MUTED);
    else if (E.kind == E_WORLD_CODE) kit_text_c(fb, r, r.y + 40, "6 LETTERS FROM A FRIEND", K_MUTED);
    else if (E.kind == E_MARK_NAME) kit_text_c(fb, r, r.y + 40, "UP TO 8 LETTERS", K_MUTED);
    else if (E.kind == E_WORLD_NAME || E.kind == E_PLAN_NAME) kit_text_c(fb, r, r.y + 40, "UP TO 8 LETTERS OR NUMBERS", K_MUTED);
    else kit_text_c(fb, r, r.y + 40, E.kind == E_PIN_NEW ? "CHOOSE 4 NUMBERS" : "ASK A PARENT", K_MUTED);
    if (E.msg[0]) kit_text_c(fb, r, r.y + 58, E.msg, K_BAD);
    int bw = 24, gap = 4, extra = E.kind == E_CHECK ? 14 : 0;
    int x = r.x + (r.w - (E.len * (bw + gap) - gap + extra)) / 2, y = r.y + 78;
    bool nm = naming();
    int nt = nm ? typed_n() : E.len, gl = (int)strlen(E.ghost);
    for (int i = 0; i < E.len; i++) {
        if (E.kind == E_CHECK && i == 4) x += extra;
        bool sel = i == E.pos;
        kit_tile(fb, (rect_t){x, y, bw, 28}, sel ? KT_ON : KT_IDLE);
        char c[2] = {E.buf[i], 0};
        tone_t col = K_TEXT;
        if (i >= nt) { c[0] = i < gl ? E.ghost[i] : sel ? proposal() : ' '; col = K_GHOST; }   /* names: not typed yet */
        bool hide = (E.kind == E_PIN_UNLOCK || E.kind == E_PIN_BONUS) && !sel;
        if (hide) c[0] = '*';
        kit_text_cs(fb, x, bw, y + 7, c, col, 2);
        if (sel) { kit_more(fb, x + 7, y - 8, true, K_MUTED); kit_more(fb, x + 7, y + 30, false, K_MUTED); }
        if (E.kind == E_CHECK && i == 1) kit_text(fb, x + bw + 1, y + 7, ":", K_TEXT);
        x += bw + gap;
    }
    if (!nm) {
        kit_text_c(fb, r, r.y + 122, HINT("UP/DOWN: CHANGE  A: NEXT", "TYPE IT, OR USE THE ARROWS"), K_MUTED);
        kit_text_c(fb, r, r.y + 140, HINT("START: DONE", "ENTER: DONE  ESC: BACK"), K_MUTED);
        return;
    }
    kit_text_c(fb, r, r.y + 116, HINT("UP/DOWN: LETTER  A: NEXT", "TYPE IT, OR USE THE ARROWS"), K_MUTED);
    kit_text_c(fb, r, r.y + 132, HINT("B: ERASE  START: DONE", "ENTER: DONE  ESC: BACK"), K_MUTED);
    if (gl) kit_text_c(fb, r, r.y + 148, E.nalt > 1 ? HINT("R: TAKE IT  L: ANOTHER", "TAB: TAKE IT  SHIFT+TAB: MORE") :
                                                    HINT("R: TAKE IT", "TAB: TAKE IT"), K_INFO);
}

/* ---------- names: ideas first, typing last ---------- */

/* Row 0 keeps the name it has, row 1 is TYPE A NAME, the rest are ideas (R: others first). */
#define NP_R   ((rect_t){8, 8, 304, 224})
#define NP_VIS 8

static int np_list(void) { return NP.kind == E_PET_NAME ? WL_PET_IDEAS : WL_WORLDS; }

static void np_current(char *out)          /* the name it has now (9) */
{
    if (NP.kind == E_PET_NAME) { pet_name(&M.pets[NP.arg], out); return; }
    int k = 0;
    for (int i = 0; i < 8; i++) out[k++] = new_name[i];
    while (k && out[k - 1] == ' ') k--;
    out[k] = 0;
}

static bool np_same(const char *a, const char *b) { return !strcmp(a, b); }

static int np_rows(void)                   /* (an idea that is the name already is not listed again) */
{
    char cur_nm[9];
    np_current(cur_nm);
    int n = words_n(np_list());
    for (int i = 0; i < words_n(np_list()); i++) if (np_same(words_at(np_list(), i), cur_nm)) { n--; break; }
    return 2 + n;
}

static const char *np_idea(int row)
{
    char cur_nm[9];
    np_current(cur_nm);
    for (int i = 0, k = 2; i < words_n(np_list()); i++) {
        const char *w = words_at(np_list(), NP.first + i);
        if (np_same(w, cur_nm)) continue;
        if (k++ == row) return w;
    }
    return "";
}

void names_open(int kind, int arg)
{
    memset(&NP, 0, sizeof NP);
    NP.kind = (int8_t)kind; NP.arg = (int8_t)arg;
    rename_slot = -1;
    menu_push(SC_NAMES, 0);
}

static void rename_open(int slot)         /* a saved world's name: its ideas, from the world list */
{
    for (int i = 0; i < 8; i++) new_name[i] = S.wname[slot][i] ? S.wname[slot][i] : ' ';
    if (!S.wname[slot][0]) { char d[9]; ui_fmt(d, sizeof d, "WORLD %d", slot); memset(new_name, ' ', 8); memcpy(new_name, d, strlen(d)); }
    names_open(E_WORLD_NAME, 0);
    rename_slot = slot;
}

static void names_take(const char *nm8)    /* (8, space padded) and back to where it was asked */
{
    if (NP.kind == E_PET_NAME) {
        char nm[9];
        memcpy(M.pets[NP.arg].name, nm8, 8);
        pet_name(&M.pets[NP.arg], nm);
        menu_pop();
        toast("SAY HELLO TO", nm);
    } else if (rename_slot >= 0) {
        memcpy(S.wname[rename_slot], nm8, 8);
        rename_slot = -1;
        settings_save();
        menu_pop();
    } else {
        memcpy(new_name, nm8, 8);
        menu_pop();
    }
    sfx(SFX_OK);
}

static void names_pick(int row)
{
    char b[9];
    if (row == 1) { sfx(SFX_OK); entry_open(NP.kind, NP.arg); return; }
    if (row == 0) np_current(b);
    else ui_fmt(b, sizeof b, "%s", np_idea(row));
    int n = (int)strlen(b);
    memset(b + n, ' ', (size_t)(8 - n));
    names_take(b);
}

static void names_update(const input_t *in, int dy)
{
    int n = np_rows();
    NP.sel = (int8_t)((NP.sel + dy + n) % n);
    if (NP.sel < NP.top) NP.top = NP.sel;
    if (NP.sel >= NP.top + NP_VIS) NP.top = (int8_t)(NP.sel - NP_VIS + 1);
    if (dy) return;
    if (in->pressed & BTN_A) { names_pick(NP.sel); return; }
    if (in->pressed & BTN_R) {                                 /* other ideas at the top */
        NP.first = (int8_t)(hash4(NP.rolls++, (int)M.frames, NP.kind, 211) % (uint32_t)words_n(np_list()));
        NP.sel = 2; NP.top = 0;
        sfx(SFX_CLICK);
        return;
    }
    if (in->pressed & (BTN_B | BTN_START)) {                   /* a pet keeps the name it was given */
        if (NP.kind == E_PET_NAME) names_pick(0);
        else { sfx(SFX_BACK); menu_pop(); }
    }
}

static void draw_names(uint16_t *fb)
{
    rect_t r = NP_R;
    char cur_nm[9];
    kit_panel(fb, r);
    np_current(cur_nm);
    kit_text(fb, r.x + 10, r.y + 8, NP.kind == E_PET_NAME ? "NAME YOUR PET" : "NAME YOUR WORLD", K_TITLE);
    int n = np_rows(), lw = NP.kind == E_PET_NAME ? 200 : r.w - 12;
    for (int k = 0; k < NP_VIS && NP.top + k < n; k++) {
        int i = NP.top + k, y = r.y + 32 + k * 18;
        bool on = i == NP.sel;
        tone_t c = on ? K_TEXT : K_MUTED;
        if (on) kit_row(fb, r.x + 6, y - 3, lw, 17);
        if (i == 1) { kit_text(fb, r.x + 14, y, "TYPE A NAME...", c); continue; }   /* a row like the others, not a heading */
        kit_text(fb, r.x + 14, y, i ? np_idea(i) : cur_nm, c);
        if (i == 0 && NP.kind != E_PET_NAME) kit_text_r(fb, r.x + r.w - 12, y, "AS IT IS", c);
    }
    if (NP.top > 0) kit_more(fb, r.x + 6 + lw / 2 - 5, r.y + 24, true, K_MUTED);
    if (NP.top + NP_VIS < n) kit_more(fb, r.x + 6 + lw / 2 - 5, r.y + 32 + NP_VIS * 18 - 3, false, K_MUTED);
    if (NP.kind == E_PET_NAME) {
        const pet_t *p = &M.pets[NP.arg];
        int bx = r.x + 6 + lw + (r.w - 12 - lw - (p->type == MOB_BOAR ? 48 : 32)) / 2;
        draw_creature(fb, bx, r.y + 70, 4, p->type, p->hat, false);
    }
    const char *a = NP.sel == 1 ? "YOUR OWN NAME, UP TO 8 LETTERS" : NP.sel == 0 && NP.kind == E_PET_NAME ? "THE NAME IT HAS NOW" :
                    NP.kind == E_PET_NAME ? "A NAME FOR YOUR PET" : "A NAME FOR YOUR WORLD";
    const char *h = HINT("A: CHOOSE    R: NEW IDEAS", "SPACE: CHOOSE    R: NEW IDEAS");
    kit_text_c(fb, r, r.y + r.h - 40, a, K_INFO);
    kit_text_c(fb, r, r.y + r.h - 22, h, K_MUTED);
}

/* ---------- inventory screen ---------- */

/* One grid from top to bottom, 9 columns: the recipes (3 rows shown), a line
   about the one under the cursor, the bag (3 rows) and the hotbar. Up / down
   go between them in the same column; Y or X (C or Z) toggles between the
   halves (the mouse wheel does not: a trackpad would flip them back and forth). */
#define INV_X   4
#define INV_Y   4
#define INV_W   312
#define INV_H   232
#define CELL    22
#define RROWS   3                          /* recipe rows shown */
#define GRID_X  (INV_X + (INV_W - 9 * CELL) / 2)
#define REC_Y   (INV_Y + 20)
#define INFO_Y  (INV_Y + 89)
#define INFO_H  17
#define GRID_Y  (INV_Y + 109)                  /* the hotbar ends at +201 */
#define FOOT_Y  (INV_Y + 205)                  /* two lines of hints */

static int grid_slot(int x, int y) { return y == 3 ? x : 9 + y * 9 + x; }
static int rec_rows(void) { return (nlist + 8) / 9; }

static void rec_show(void)                 /* scroll so the recipe under the cursor shows */
{
    int row = cur / 9;
    if (row < scroll) scroll = row;
    if (row >= scroll + RROWS) scroll = row - RROWS + 1;
}

static void craft_some(bool all)
{
    if (M.mode == MODE_CREATIVE) {
        int id = list[cur];
        inv_add(id, items[id].kind >= K_PICK ? 1 : 64);
        sfx(SFX_PICKUP);
        return;
    }
    int r = list[cur], made = 0;
    while (can_craft(r) && inv_room(recipes[r].out) >= recipes[r].n && (all ? made < 64 : !made)) { craft(r); made++; }
    if (!made) { sfx(SFX_NO); tally_ev(TE_CRAFT_NONE); trail(TK_CRAFT_NONE, recipes[r].out); return; }
    tally_ev(all ? TE_CRAFT_ALL : TE_CRAFT);
    sfx(SFX_CRAFT);
    craft_goals(recipes[r].out);
}

static void bag_ok(void)
{
    int i = grid_slot(gx, gy);
    slot_t *s = &P.inv[i];
    if (!hand.n) {                                          /* pick up */
        if (!s->n) return;
        hand = *s; hand_from = i;
        s->n = 0; s->id = 0;
        hotbar_forget(i);
    } else if (s->n && s->id == hand.id && items[s->id].kind < K_PICK && s->n < 64) {   /* merge */
        int k = 64 - s->n < hand.n ? 64 - s->n : hand.n;
        s->n = (uint8_t)(s->n + k); hand.n = (uint8_t)(hand.n - k);
        if (!hand.n) { hand.id = 0; hand_from = -1; }
    } else {                                                /* place / swap */
        slot_t t = *s; *s = hand; hand = t;
        hand_from = hand.n ? i : -1;
    }
    tally_ev(TE_MOVE);
    sfx(SFX_PICKUP);
}

/* L / Q: the stack in hand or under the cursor to the trash; on an empty slot, back. */
static void bag_trash(void)
{
    int i = grid_slot(gx, gy);
    slot_t *s = &P.inv[i];
    if (hand.n || s->n) { tally_ev(TE_TRASH); trail(TK_TRASH, hand.n ? hand.id : s->id); }
    if (hand.n) { trashed = hand; hand = (slot_t){0, 0, 0}; hand_from = -1; }
    else if (s->n) { trashed = *s; *s = (slot_t){0, 0, 0}; hotbar_forget(i); }
    else if (trashed.n) { *s = trashed; trashed = (slot_t){0, 0, 0}; tally_ev(TE_UNTRASH); sfx(SFX_PICKUP); return; }
    else return;
    sfx(SFX_TOOL_BREAK);
}

static void inv_update(const input_t *in, int dx, int dy)
{
    if (area == 0) {
        int col = cur % 9, start = cur - col, len = nlist - start < 9 ? nlist - start : 9;
        if (dx) cur = start + (col + dx + len) % len;
        if (dy) {
            int row = cur / 9 + dy;
            if (row >= rec_rows()) { area = 1; gx = col; gy = 0; }
            else if (row >= 0) cur = row * 9 + col < nlist ? row * 9 + col : nlist - 1;
        }
    } else {
        gx = (gx + dx + 9) % 9;
        gy += dy;
        if (gy < 0) {
            gy = 0;
            if (nlist) { int row = rec_rows() - 1; area = 0; cur = row * 9 + gx < nlist ? row * 9 + gx : nlist - 1; }
        }
        if (gy > 3) gy = 3;
    }
    if ((in->pressed & (BTN_X | BTN_Y)) && !(in->held & BTN_WHEEL) && nlist) area = !area;   /* one key toggles; each half keeps its place */
    if (nlist) rec_show();
    if (area == 0 && M.mode != MODE_CREATIVE) st_cur[station] = (int8_t)list[cur];

    if (area == 0) {
        if (in->pressed & BTN_A) craft_some(false);
        if (in->pressed & BTN_R) craft_some(true);
    } else {
        if (in->pressed & BTN_A) bag_ok();
        if (in->pressed & BTN_R) { inv_sort(); tally_ev(TE_SORT); trail(TK_SORT, 0); sfx(SFX_PICKUP); }
        if (in->pressed & BTN_L) bag_trash();
    }
    if (in->pressed & (BTN_B | BTN_START | BTN_SELECT)) { sfx(SFX_BACK); close_menu(); }
}


static bool rec_ok(int k)                  /* recipe k of the list can be made now, and fits */
{
    const recipe_t *r = &recipes[list[k]];
    return can_craft(list[k]) && inv_room(r->out) >= r->n;
}

/* A recipe's cell: what it can make now in a green frame (with how many it
   makes); the rest dimmed, frameless. */
static void rec_cell(uint16_t *fb, int x, int y, int k, bool hi)
{
    if (M.mode == MODE_CREATIVE) {
        slot_t s = {(uint8_t)list[k], 1, 0};
        kit_slot(fb, x, y, &s, hi);
        return;
    }
    const recipe_t *r = &recipes[list[k]];
    bool ok = can_craft(list[k]);
    kit_tile(fb, (rect_t){x, y, CELL, CELL}, hi ? KT_ON : ok ? KT_READY : KT_COLD);
    if (!ok) { kit_item(fb, x + 3, y + 3, r->out, KI_DIM); return; }
    kit_item(fb, x + 3, y + 3, r->out, KI_NORMAL);
    if (r->n > 1) kit_count(fb, x, y, r->n);
}

/* The line between recipes and bag: what the recipe makes and how many, and
   each thing it needs as have/need (red: not enough); in the bag the thing
   under the cursor, and the trash while it holds something. */
static void draw_info(uint16_t *fb)
{
    int y = INFO_Y;
    kit_row(fb, INV_X + 6, y, INV_W - 12, INFO_H);
    if (area == 0 && nlist) {
        if (M.mode == MODE_CREATIVE) { kit_text(fb, INV_X + 10, y + 4, items[list[cur]].name, K_TEXT); return; }
        const recipe_t *r = &recipes[list[cur]];
        bool ok = can_craft(list[cur]), room = inv_room(r->out) >= r->n;
        char name[24];
        if (r->n > 1) ui_fmt(name, (int)sizeof name, "%d %s", r->n, items[r->out].name);
        else ui_fmt(name, (int)sizeof name, "%s", items[r->out].name);
        kit_text(fb, INV_X + 10, y + 4, name, ok ? K_TEXT : K_MUTED);
        int right = INV_X + INV_W - 10;
        if (ok && !room) { kit_text_r(fb, right, y + 4, "BAG FULL", K_BAD); return; }
        char c[3][8];
        int w = 0;
        for (int i = 0; i < 3; i++) {
            c[i][0] = 0;
            if (!r->in[i][1]) continue;
            int have = inv_count(r->in[i][0]);
            ui_fmt(c[i], (int)sizeof c[i], "%d/%d", have > 99 ? 99 : have, r->in[i][1]);
            w += (w ? 8 : 0) + kit_chip(0, 0, 0, 0, c[i], K_TEXT);
        }
        int x = right - w;
        if (x < INV_X + 10 + kit_width(name) + 8) x = INV_X + 10 + kit_width(name) + 8;   /* never over the name */
        for (int i = 0; i < 3; i++) {
            if (!c[i][0]) continue;
            x += kit_chip(fb, x, y, r->in[i][0], c[i], inv_count(r->in[i][0]) >= r->in[i][1] ? K_TEXT : K_BAD) + 8;
        }
        return;
    }
    const slot_t *s = hand.n ? &hand : &P.inv[grid_slot(gx, gy)];
    if (s->n) kit_text(fb, INV_X + 10, y + 4, items[s->id].name, K_TEXT);
    if (trashed.n) {                                       /* the trash: Q on an empty slot brings it back */
        bool back = !s->n;
        const char *t = back ? HINT("L: UNDO", "Q: UNDO") : "TRASH";
        int tx = INV_X + INV_W - 10 - kit_width(t);
        kit_text(fb, tx, y + 4, t, back ? K_TITLE : K_MUTED);
        kit_item(fb, tx - 20, y, trashed.id, KI_NORMAL);
    }
}

static void draw_inv(uint16_t *fb)
{
    kit_panel(fb, (rect_t){INV_X, INV_Y, INV_W, INV_H});
    const char *head = M.mode == MODE_CREATIVE ? "CREATIVE: TAKE ANYTHING" : station == ST_TABLE ? "CRAFTING TABLE" :
                       station == ST_FURNACE ? "FURNACE" : "INVENTORY";
    char top[16];                                          /* how many recipes can be made now, or how full the bag is */
    int used = 0, can = 0;
    for (int i = 0; i < INV_N; i++) used += P.inv[i].n > 0;
    if (area == 0 && M.mode != MODE_CREATIVE && nlist) {
        for (int k = 0; k < nlist; k++) can += can_craft(list[k]);
        ui_fmt(top, (int)sizeof top, "CAN MAKE %d", can);
    } else ui_fmt(top, (int)sizeof top, "BAG %d/%d", used, INV_N);
    kit_title(fb, (rect_t){INV_X, INV_Y, INV_W, INV_H}, head, top, area == 0 && can ? K_GOOD : used == INV_N ? K_BAD : K_MUTED);

    for (int row = 0; row < RROWS; row++)
        for (int c = 0; c < 9; c++) {
            int k = (scroll + row) * 9 + c;
            if (k < nlist) rec_cell(fb, GRID_X + c * CELL, REC_Y + row * CELL, k, area == 0 && k == cur);
        }
    int rows = rec_rows();
    if (rows > RROWS) {                                    /* more rows: a scroll bar and where it is */
        int bx = GRID_X + 9 * CELL + 6, bh = RROWS * CELL;
        kit_scrollbar(fb, bx, REC_Y, bh, scroll, RROWS, rows);
        char m[12];
        ui_fmt(m, (int)sizeof m, "%d/%d", scroll + RROWS, rows);
        kit_text(fb, bx + 6, REC_Y + bh - 10, m, K_MUTED);
        if (scroll > 0) kit_more(fb, bx + 8, REC_Y + 2, true, K_MUTED);
        if (scroll + RROWS < rows) kit_more(fb, bx + 8, REC_Y + bh - 20, false, K_TITLE);
    }

    draw_info(fb);

    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 9; x++) {
            int s = grid_slot(x, y), py = GRID_Y + y * CELL + (y == 3 ? 4 : 0);
            kit_slot_pop(fb, GRID_X + x * CELL, py, &P.inv[s], area == 1 && x == gx && y == gy, slot_pop(s));   /* what was just made pops */
        }
    if (hand.n) {
        int py = GRID_Y + gy * CELL + (gy == 3 ? 4 : 0);
        kit_slot(fb, GRID_X + gx * CELL + 9, py - 9, &hand, true);
    }

    /* two lines: what the buttons do here, then how to get around and out */
    bool can_act = area == 1 || M.mode == MODE_CREATIVE || (nlist && rec_ok(cur));
    const char *act = area == 0 ? (M.mode == MODE_CREATIVE ? HINT("A: TAKE", "SPACE: TAKE") :
                                                            HINT("A: CRAFT  R: ALL", "SPACE: CRAFT  R: ALL")) :
                                  HINT("A: MOVE  R: SORT  L: TRASH", "SPACE: MOVE  R: SORT  Q: TRASH");
    const char *go = !nlist ? HINT("B: CLOSE", "E: CLOSE") :
                     area == 0 ? HINT("Y: BAG   B: CLOSE", "C: BAG   E: CLOSE") :
                                 HINT("Y: RECIPES   B: CLOSE", "C: RECIPES   E: CLOSE");
    kit_footer(fb, (rect_t){INV_X, INV_Y, INV_W, INV_H}, FOOT_Y, act, can_act, go);
}

/* ---------- goals screen: GOALS, LIGHTS (and REQUESTS) tabs ---------- */

#define GOAL_ROWS 7
#define GOALS_R ((rect_t){8, 8, 304, 224})
#define LT_VIS 7
static int rq_rows[MAX_PETS], rq_n, rq_sel;
/* LIGHTS rows: the next light, the star chart's others near, the seven kinds */
enum { LT_NEXT = 100, LT_KIND0 = 110 };
static uint8_t lt_rows[1 + 6 + NWK];
static int lt_n, lt_sel, lt_top;
static wonder_t lt_near[6];
static int lt_nnear;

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
    ui_fmt(b, sizeof b, "LIGHTS %d/%d", ngifts(), NWK);
    ui_fmt(c, sizeof c, "KEEPS %d", keeps_n());
    const char *labels[NTAB_SHOWN] = {plan_on() ? "PLAN *" : "PLAN", c, b};   /* (a: the goal list's, cut) */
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
    if (ng >= 0) {
        kit_text(fb, r.x + 8, r.y + 156, "HOW:", K_TITLE);
        kit_paragraph(fb, r.x + 56, r.y + 156, r.w - 64, goal_hint[ng], K_TEXT);
    } else kit_text_c(fb, r, r.y + 156, "EVERY GOAL DONE: SEE THE LIGHTS", K_GOOD);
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
            if (on) help = row == LT_NEXT ? (w.gold ? "A GOLDEN ONE! ITS PILLAR IS BLUE" : "FOLLOW ITS PILLAR IN THE SKY")
                                          : (w.gold ? "A GOLDEN ONE: A: MAKE IT THE NEXT" : "A: MAKE THIS THE NEXT LIGHT");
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
    if (!M.awake) help = "THE OLD LIGHTS WAKE AFTER A NIGHT";
    ui_fmt(t, sizeof t, "LIT %u   GOLDEN %u   GIFTS %d/%d", M.lit, M.golden, ngifts(), NWK);
    kit_text_c(fb, r, r.y + 158, t, K_TITLE);
    kit_text_c(fb, r, r.y + 178, help, K_INFO);
}

/* PETS: what each pet would love a photo of (requests.c). */
static void pets_rows(void)
{
    rq_n = 0;
    for (int p = 0; p < MAX_PETS; p++) if (M.req[p].on && M.pets[M.req[p].pet].type) rq_rows[rq_n++] = p;
    if (rq_sel >= rq_n) rq_sel = rq_n ? rq_n - 1 : 0;
}

static void draw_pets(uint16_t *fb, rect_t r)
{
    char t[40];
    int np = npets();
    for (int k = 0; k < rq_n; k++) {
        int y = r.y + 30 + k * 22;
        if (k == rq_sel) kit_row(fb, r.x + 6, y - 4, r.w - 12, 19);
        request_text(rq_rows[k], t, sizeof t);
        kit_text(fb, r.x + 12, y, t, k == rq_sel ? K_TEXT : K_MUTED);
    }
    const char *a = !np ? "NO PETS YET: FEED A BOAR OR BUNNY" : !rq_n ? "NEW IDEAS COME WITH THE MORNING" : request_help(rq_rows[rq_sel]);
    kit_text_c(fb, r, r.y + 140, a, K_INFO);
    ui_fmt(t, sizeof t, "PHOTOS YOUR PETS LOVED: %u", M.req_done);
    kit_text_c(fb, r, r.y + 160, t, K_TITLE);
}

/* KEEPS: each keep (A sets its work), then the marches (A pays an open one's charter); the works' day, the
   price they are slowest to (the bottleneck), and what the network has. */
static int kp_sel;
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

static void draw_keeps(uint16_t *fb, rect_t r)
{
    char t[80], u[16];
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
            ui_fmt(t, sizeof t, "%d %s%s, %s", i + 1, s >= MAX_KEEPS ? "MARCH " : "", keep_kind_name[kp->kind], work_name[kp->work]);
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
        kit_text_rs(fb, r.x + r.w - 10, y + 4, t, on ? K_TEXT : K_MUTED, 1);   /* (small: the row's name has the room) */
    }
    if (!n) {
        kit_text_c(fb, r, r.y + 40, "NO KEEPS YET", K_TEXT);
        kit_text_cs(fb, r.x, r.w, r.y + 62, "HOLD A BEACON TO SEE A SITE'S NUMBERS, PLACE IT TO FOUND A KEEP", K_INFO, 1);
        kit_text_cs(fb, r.x, r.w, r.y + 74, "A BEACON: 3 GEM 5 IRON 1 TORCH AT A TABLE", K_MUTED, 1);
    } else if (kp_sel < nk) {
        int s = keep_slot(kp_sel);
        const keep_t *kp = keep_get(s);
        uint16_t y[NKR];
        keep_land_yield(s, y);
        if (kp->work) {
            tenths(u, sizeof u, works_rate(s));
            res_line(t, sizeof t, "", works_in[kp->work - 1]);
            char v[80];
            ui_fmt(v, sizeof v, "MAKES %s %s A DAY, EACH:%s", u, prod_name[kp->work - 1], t);
            kit_text_sc(fb, r.x + 10, r.y + 116, v, K_INFO, 1);
        } else {
            res_line(t, sizeof t, "A DAY:", y);
            kit_text_sc(fb, r.x + 10, r.y + 116, t, K_INFO, 1);
        }
        if (s < MAX_KEEPS) {
            res_line(t, sizeof t, "IN ITS STORE:", kp->store);
            if (!strchr(t + 12, ' ')) ui_fmt(t, sizeof t, "IN ITS STORE: NOTHING YET (IT FILLS AT DAWN)");
        } else {
            const uint16_t *ms = march_store_of(s - MAX_KEEPS);
            res_line(t, sizeof t, "ITS MARCH'S STORE:", ms);
            prod_line(t, sizeof t, ms + NKR);
            if (!strchr(t + 17, ' ')) ui_fmt(t, sizeof t, "ITS MARCH'S STORE: EMPTY (ITS ROADS CARRY IT HOME)");
        }
        kit_text_sc(fb, r.x + 10, r.y + 126, t, K_TEXT, 1);
        ui_fmt(t, sizeof t, "%s.  A: %s", keep_kind_does[kp->kind], kp->work == KW_LANTERN ? "GATHER" : kp->work ? "MAKE LANTERNS" : "MAKE TORCHES");
        kit_text_sc(fb, r.x + 10, r.y + 136, t, K_MUTED, 1);
    } else {
        int i = kp_sel - nk, set, ring, sector, st, x, z;
        march_row(i, &set, &ring, &sector, &st, &x, &z);
        if (st == MS_LIVE) {
            uint16_t raw[NKR], prod[NPROD];
            march_charter(i, raw, prod);
            res_line(t, sizeof t, "CHARTER:", raw);
            prod_line(t, sizeof t, prod);
            bool ok = true;
            for (int q = 0; q < NKR; q++) ok &= keep_have(q) >= raw[q];
            for (int q = 0; q < NPROD; q++) ok &= net_have(NKR + q) >= prod[q];
            ui_fmt(t + strlen(t), sizeof t - strlen(t), ok ? "  A: PAY IT" : "");
            kit_text_sc(fb, r.x + 10, r.y + 116, t, ok ? K_GOOD : K_TEXT, 1);
            int rec = march_record(set), d = march_days(i);
            if (rec >= 0) ui_fmt(t, sizeof t, "CLAIMED %d DAY%s AGO.  YOUR BEST FOR THIS LAND: %d", d, d == 1 ? "" : "S", rec);
            else ui_fmt(t, sizeof t, "CLAIMED %d DAY%s AGO.  A LAND NEW TO YOU", d, d == 1 ? "" : "S");
            kit_text_sc(fb, r.x + 10, r.y + 136, t, K_MUTED, 1);
        } else {
            ui_fmt(t, sizeof t, st == MS_FRONT ? "MASTER AN OPEN MARCH, THEN CLAIM: %d LANTERNS" : "CLAIM IT AT A BEACON THERE: %d LANTERNS", march_claim_cost(x, z));
            kit_text_sc(fb, r.x + 10, r.y + 116, t, st == MS_FRONT ? K_MUTED : K_INFO, 1);
            t[0] = 0;
            for (int q = 0; q < NMRULE; q++)
                if (set >> q & 1) { int len = (int)strlen(t); ui_fmt(t + len, sizeof t - (size_t)len, "%s%s: %s", len ? "; " : "", march_rule_name[q], march_rule_does[q]); }
            kit_text_sc(fb, r.x + 10, r.y + 136, t, K_MUTED, 1);
        }
        char v[72];
        march_land_text(set, ring, v, sizeof v);
        ui_fmt(t, sizeof t, "RING %d %s", ring, v);
        kit_text_sc(fb, r.x + 10, r.y + 126, t, K_TEXT, 1);
    }
    int rate[NPROD] = {0};
    for (int s = 0; s < KEEPS_ALL; s++) { const keep_t *kp = keep_get(s); if (kp && kp->work) rate[kp->work - 1] += works_rate(s); }
    char a[16], b[16];
    tenths(a, sizeof a, rate[0]); tenths(b, sizeof b, rate[1]);
    ui_fmt(t, sizeof t, "THE WORKS MAKE %s TORCHES, %s LANTERNS A DAY", a, b);
    kit_text_sc(fb, r.x + 10, r.y + 150, t, K_TITLE, 1);
    char w[48];
    int d = works_wait(w, sizeof w);
    if (d == -3) ui_fmt(t, sizeof t, "NEXT: CLAIM A MARCH (PAST %d BLOCKS: WALK IN TO SEE ITS LAND)", 256);
    else if (d < 0) ui_fmt(t, sizeof t, "NEXT: %s", w);
    else if (d == 0) ui_fmt(t, sizeof t, "NEXT: %s, READY NOW", w);
    else ui_fmt(t, sizeof t, "NEXT: %s, THE WORKS NEED %d DAY%s", w, d, d == 1 ? "" : "S");
    kit_text_sc(fb, r.x + 10, r.y + 160, t, d == -1 ? K_BAD : d == 0 ? K_GOOD : K_INFO, 1);
    uint16_t h[NKR], pr[NPROD];
    for (int q = 0; q < NKR; q++) { int v = keep_have(q); h[q] = (uint16_t)(v > 9999 ? 9999 : v); }
    res_line(t, sizeof t, "YOU HAVE:", h);
    kit_text_sc(fb, r.x + 10, r.y + 172, t, K_INFO, 1);
    for (int q = 0; q < NPROD; q++) pr[q] = (uint16_t)net_have(NKR + q);
    ui_fmt(t, sizeof t, "AND %d TORCHES, %d LANTERNS.  MARCHES CLAIMED: %d", pr[0], pr[1], marches_claimed());
    kit_text_sc(fb, r.x + 10, r.y + 182, t, K_INFO, 1);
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
static int kf_x, kf_y, kf_z, kf_sel, kf_state;
static uint16_t kf_site[NKR];
static int kf_shared;
void keep_spot(int x, int y, int z)
{
    int ring, sector;
    kf_x = x; kf_y = y; kf_z = z; kf_sel = 0;
    march_see(x, z);
    kf_state = march_at(x, z, &ring, &sector);
    keep_site(x, z, kf_site, &kf_shared);
}

static void draw_march_claim(uint16_t *fb, rect_t r)
{
    char t[80], m[40];
    int ring, sector, set = march_rules(kf_x, kf_z);
    march_at(kf_x, kf_z, &ring, &sector);
    march_title(set, m, sizeof m);
    if (kf_state == MS_LOCKED) {
        ui_fmt(t, sizeof t, "RING %d", ring);
        kit_text_c(fb, r, r.y + 8, t, K_TITLE);
        kit_text_cs(fb, r.x, r.w, r.y + 60, "THIS LAND IS NOT YET KNOWN", K_TEXT, 1);
        ui_fmt(t, sizeof t, "CLAIM A MARCH IN RING %d TO OPEN RING %d", ring - 1, ring);
        kit_text_cs(fb, r.x, r.w, r.y + 76, t, K_INFO, 1);
        return;
    }
    ui_fmt(t, sizeof t, kf_state == MS_OPEN || kf_state == MS_FRONT ? "CLAIM THE %s MARCH" : "THE %s MARCH", m);
    kit_text_c(fb, r, r.y + 8, t, K_TITLE);
    march_land_text(set, ring, t, sizeof t);
    ui_fmt(m, sizeof m, "RING %d, ", ring);
    char v[96];
    ui_fmt(v, sizeof v, "%s%s", m, t);
    kit_text_cs(fb, r.x, r.w, r.y + 26, v, K_INFO, 1);
    int y = r.y + 40;
    for (int q = 0; q < NMRULE; q++)
        if (set >> q & 1) {
            ui_fmt(t, sizeof t, "%s: %s%s", march_rule_name[q], march_rule_does[q], march_mastered(q) ? " (MASTERED)" : "");
            kit_text_cs(fb, r.x, r.w, y, t, K_TEXT, 1);
            y += 10;
        }
    if (kf_state == MS_SETTLED || kf_state == MS_FULL) {
        kit_text_cs(fb, r.x, r.w, r.y + 100, kf_state == MS_FULL ? "IT HOLDS ITS FOUR KEEPS" : "SETTLED: IT SENDS WHAT IT MAKES TO YOUR KEEPS", K_MUTED, 1);
        return;
    }
    uint16_t raw[NKR], prod[NPROD], mul[NKR], yv[NKR];
    march_land(set, ring, mul);
    for (int q = 0; q < NKR; q++) yv[q] = (uint16_t)(kf_site[q] * mul[q] / 100);
    res_line(t, sizeof t, "ITS FIRST KEEP, A ROAD HERE, A DAY:", yv);
    kit_text_cs(fb, r.x, r.w, r.y + 80, t, K_TEXT, 1);
    kit_text_cs(fb, r.x, r.w, r.y + 90, "ITS STORE IS ITS OWN: EACH ROAD CARRIES SOME HOME AT DAWN", K_MUTED, 1);
    march_charter_at(kf_x, kf_z, raw, prod);
    res_line(t, sizeof t, "TO MASTER IT, ITS CHARTER:", raw);
    prod_line(t, sizeof t, prod);
    kit_text_cs(fb, r.x, r.w, r.y + 108, t, K_INFO, 1);
    ui_fmt(t, sizeof t, "NIGHTS HERE WITHOUT A WATCH: +%d GLOOMS", march_night_open(kf_x, kf_z));
    kit_text_cs(fb, r.x, r.w, r.y + 120, t, K_MUTED, 1);
    int rec = march_record(set);
    if (rec >= 0) ui_fmt(t, sizeof t, "YOUR BEST FOR THIS LAND: MASTERED IN %d DAYS", rec);
    else ui_fmt(t, sizeof t, "A KIND OF LAND NEW TO YOU");
    kit_text_cs(fb, r.x, r.w, r.y + 132, t, K_MUTED, 1);
    int c = march_claim_cost(kf_x, kf_z), have = net_have(NKR + NP_LANTERN);
    if (kf_state == MS_FRONT) ui_fmt(t, sizeof t, "MASTER AN OPEN MARCH FIRST (AT MOST %d WAIT)", MARCH_FRONT);
    else ui_fmt(t, sizeof t, "IT COSTS %d LANTERNS.  YOU HAVE %d", c, have);
    kit_text_cs(fb, r.x, r.w, r.y + 154, t, kf_state == MS_OPEN && have >= c ? K_GOOD : K_BAD, 1);
    if (kf_state == MS_OPEN && have < c) kit_text_cs(fb, r.x, r.w, r.y + 166, "SET A KEEP TO MAKE LANTERNS: PAUSE, PLAN, KEEPS, A", K_MUTED, 1);
}

static void draw_keep_found(uint16_t *fb)
{
    rect_t r = GOALS_R;
    char t[80];
    kit_panel(fb, r);
    if (kf_state != MS_HOME && kf_state != MS_LIVE) {
        draw_march_claim(fb, r);
        bool ok = kf_state == MS_OPEN && net_have(NKR + NP_LANTERN) >= march_claim_cost(kf_x, kf_z);
        kit_text_c(fb, r, r.y + r.h - 22, kf_state != MS_OPEN ? HINT("B: BACK", "ESC: BACK") : ok ? HINT("A: CLAIM IT   B: LATER", "SPACE: CLAIM IT   ESC: LATER")
                                                                                       : HINT("NOT ENOUGH YET   B: LATER", "NOT ENOUGH YET   ESC: LATER"), K_MUTED);
        return;
    }
    int mt, live = march_keep_cost_mul(kf_x, kf_z, &mt);
    if (live) ui_fmt(t, sizeof t, "FOUND MARCH KEEP %d OF 4", mt);
    else ui_fmt(t, sizeof t, "FOUND KEEP %d", keeps_n() + 1);
    kit_text_c(fb, r, r.y + 8, t, K_TITLE);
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
    kit_text_cs(fb, r.x, r.w, r.y + 26, t, K_INFO, 1);
    ui_fmt(t, sizeof t, "HELD BY YOUR OTHER KEEPS: %d%%   NIGHTS HERE: +%d GLOOMS", kf_shared, keep_danger_add((float)kf_x, (float)kf_z));
    kit_text_cs(fb, r.x, r.w, r.y + 36, t, kf_shared >= 50 ? K_BAD : K_MUTED, 1);
    for (int k = 0; k < NKD; k++) {
        int y = r.y + 52 + k * 34;
        bool on = k == kf_sel, ok = keep_afford(k, kf_x, kf_z);
        if (on) kit_row(fb, r.x + 6, y - 3, r.w - 12, 33);
        kit_text(fb, r.x + 10, y, keep_kind_name[k], on ? K_TEXT : K_MUTED);
        uint16_t c[NKR], yv[NKR];
        keep_cost(k, kf_x, kf_z, c);
        res_line(t, sizeof t, "", c);
        kit_text_r(fb, r.x + r.w - 10, y, t + 1, ok ? K_GOOD : K_BAD);
        keep_yield(k, land, yv);
        kit_text_sc(fb, r.x + 10, y + 13, keep_kind_does[k], on ? K_INFO : K_MUTED, 1);
        res_line(t, sizeof t, "A DAY:", yv);
        kit_text_sc(fb, r.x + 10, y + 22, t, on ? K_TEXT : K_MUTED, 1);
    }
    uint16_t h[NKR];
    for (int q = 0; q < NKR; q++) { int v = keep_have_at(q, kf_x, kf_z); h[q] = (uint16_t)(v > 9999 ? 9999 : v); }
    res_line(t, sizeof t, live ? "YOU HAVE (BAG AND THE MARCH'S STORE):" : "YOU HAVE (BAG AND STORES):", h);
    kit_text_cs(fb, r.x, r.w, r.y + 190, t, K_INFO, 1);
    kit_text_c(fb, r, r.y + r.h - 22, keep_afford(kf_sel, kf_x, kf_z) ? HINT("A: FOUND IT   B: LATER", "SPACE: FOUND IT   ESC: LATER")
                                                                        : HINT("NOT ENOUGH YET   B: LATER", "NOT ENOUGH YET   ESC: LATER"), K_MUTED);
}

static void keep_found_update(const input_t *in, int dy)
{
    if (kf_state != MS_HOME && kf_state != MS_LIVE) {
        if (kf_state == MS_OPEN && (in->pressed & BTN_A)) {
            if (!march_claim(kf_x, kf_y, kf_z)) { sfx(SFX_NO); return; }
            char a[48], m[40];
            march_title(march_rules(kf_x, kf_z), m, sizeof m);
            ui_fmt(a, sizeof a, "THE %s MARCH IS YOURS", m);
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
        if (live) ui_fmt(a, sizeof a, "MARCH KEEP %d: A %s", mt, keep_kind_name[kf_sel]);
        else ui_fmt(a, sizeof a, "KEEP %d: A %s", keeps_n(), keep_kind_name[kf_sel]);
        sfx(SFX_OK);
        close_menu();
        toast_now(a, live ? "ITS LAND YIELDS INTO ITS MARCH AT DAWN" : "ITS LAND YIELDS INTO IT AT DAWN");
        return;
    }
    if (in->pressed & (BTN_B | BTN_START)) { sfx(SFX_BACK); close_menu(); toast_now("THE BEACON WAITS", "PRESS A ON IT TO FOUND THE KEEP"); }
}

static void draw_goals(uint16_t *fb)
{
    rect_t r = GOALS_R;
    kit_panel(fb, r);
    goals_tabs(fb, r);
    if (goal_tab == TAB_PLAN) plan_tab_draw(fb, r);
    else if (goal_tab == TAB_KEEPS) draw_keeps(fb, r);
    else if (goal_tab == TAB_GOALS) draw_goal_list(fb, r);
    else if (goal_tab == TAB_LIGHTS) draw_lights(fb, r);
    else draw_pets(fb, r);
    int sx, sy, sz;
    const char *h = goal_tab == TAB_PLAN ? HINT("A: CHOOSE   L/R: TABS   B: BACK", "SPACE: CHOOSE  Q/R: TABS  ESC") :
                    goal_tab == TAB_LIGHTS ? HINT("A: GUIDE ME   L/R: TABS   B: BACK", "SPACE: GUIDE ME  Q/R: TABS  ESC") :
                    goal_tab == TAB_KEEPS ? HINT("A: WORK OR PAY  L/R: TABS  B: BACK", "SPACE: WORK OR PAY  Q/R: TABS  ESC") :
                    goal_tab == TAB_PETS && rq_n ? (request_spot(rq_rows[rq_sel], &sx, &sy, &sz) ? HINT("A: GUIDE ME THERE  L/R: TABS", "SPACE: GUIDE ME  Q/R: TABS") :
                                                    HINT("A: CAMERA   L/R: TABS   B: BACK", "SPACE: CAMERA  Q/R: TABS  ESC")) :
                                             HINT("L/R: TABS   B: BACK", "Q/R: TABS   ESC: BACK");
    kit_text_c(fb, r, r.y + r.h - 22, h, K_MUTED);
}

static void goals_update(const input_t *in, int dy)
{
    if (in->pressed & (BTN_L | BTN_R)) {
        tab_from = goal_tab; tab_dir = in->pressed & BTN_R ? 1 : -1; tab_t = TAB_WIPE;
        goal_tab = (goal_tab + (in->pressed & BTN_R ? 1 : NTAB_SHOWN - 1)) % NTAB_SHOWN;   /* the plan, the keeps, the lights */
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
        if (!dy && (in->pressed & BTN_A)) keeps_tab_a();
        else if (in->pressed & (BTN_B | BTN_START)) { sfx(SFX_BACK); menu_pop(); }
        return;
    }
    if (goal_tab == TAB_GOALS) {
        scroll += dy;
        if (scroll > NGOAL - GOAL_ROWS) scroll = NGOAL - GOAL_ROWS;
        if (scroll < 0) scroll = 0;
        if (in->pressed & (BTN_A | BTN_B | BTN_START)) menu_pop();
        return;
    }
    if (goal_tab == TAB_PETS) {
        pets_rows();
        if (rq_n) rq_sel = (rq_sel + dy + rq_n) % rq_n;
        if (dy) return;
        int x, y, z;
        if ((in->pressed & BTN_A) && rq_n) {
            if (request_spot(rq_rows[rq_sel], &x, &y, &z)) {
                if (guide_to(SP_PHOTO, 0, x, y, z)) { sfx(SFX_OK); menu_open(SC_PLAY, 0); toast_now("FOLLOW THE ARROW", "TO WHERE THAT PHOTO WAS TAKEN"); }
                else toast_now("YOU ARE THERE", "MATCH THE VIEW, THEN TAKE IT");
            } else if (cur_slot > 0) { sfx(SFX_OK); close_menu(); camera_open(); }
            return;
        }
        if (in->pressed & (BTN_B | BTN_START)) { sfx(SFX_BACK); menu_pop(); }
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
            if (guide_to(SP_LIGHT, 0, w.x, w.y, w.z)) { sfx(SFX_OK); menu_open(SC_PLAY, 0); toast_now("FOLLOW THE ARROW TO", wonder_name[w.kind]); }
            return;
        }
        if (row < LT_NEXT) { wonders_choose(&lt_near[row]); lt_sel = 0; sfx(SFX_OK); return; }
        sfx(SFX_CLICK);
        return;
    }
    if (in->pressed & (BTN_B | BTN_START)) { sfx(SFX_BACK); menu_pop(); }
}

/* ---------- album ---------- */

#define AL_COLS 10
#define AL_ROWS 5
#define ALBUM_R ((rect_t){4, 4, 312, 232})

static void album_update(const input_t *in, int dx, int dy)
{
    cur += dx + dy * AL_COLS;
    if (cur < 0) cur = 0;
    if (cur >= nalbum) cur = nalbum - 1;
    int row = cur / AL_COLS;
    if (row < scroll) scroll = row;
    if (row >= scroll + AL_ROWS) scroll = row - AL_ROWS + 1;
    if (in->pressed & (BTN_A | BTN_B | BTN_START | BTN_SELECT)) menu_pop();
}

static void draw_album(uint16_t *fb)
{
    rect_t r = ALBUM_R;
    kit_panel(fb, r);
    char t[40];
    ui_fmt(t, sizeof t, "COLLECTION  %d / %d", album_count(), nalbum);
    kit_text(fb, r.x + 8, r.y + 5, t, K_TITLE);
    int x0 = r.x + (r.w - AL_COLS * 24) / 2;
    for (int row = 0; row < AL_ROWS; row++)
        for (int c = 0; c < AL_COLS; c++) {
            int k = (scroll + row) * AL_COLS + c, x = x0 + c * 24, y = r.y + 24 + row * 24;
            if (k >= nalbum) break;
            bool sel = k == cur, found = album_has(k);
            kit_tile(fb, (rect_t){x, y, 22, 22}, sel ? KT_ON : found ? KT_IDLE : KT_COLD);
            album_icon(fb, x + 3, y + 3, k, found);
        }
    if (scroll > 0) kit_more(fb, r.x + r.w - 14, r.y + 27, true, K_MUTED);
    if ((scroll + AL_ROWS) * AL_COLS < nalbum) kit_more(fb, r.x + r.w - 14, r.y + 135, false, K_MUTED);
    bool found = album_has(cur);
    kit_text(fb, r.x + 8, r.y + 148, found ? album_name(cur) : "???", found ? K_TEXT : K_MUTED);
    kit_paragraph(fb, r.x + 8, r.y + 168, r.w - 16, found ? "FOUND!" : album_hint(cur), found ? K_GOOD : K_MUTED);
    int next = -1;
    for (int h = 1; h < NHAT && next < 0; h++) if (hat_need(h) && !hat_unlocked(h)) next = h;
    if (next > 0) ui_fmt(t, sizeof t, "NEXT HAT AT %d: %s", hat_need(next), hat_name[next]);
    else ui_fmt(t, sizeof t, "HATS: SEE THE WARDROBE");
    kit_footer(fb, r, r.y + 198, t, true, HINT("B: BACK", "ESC: BACK"));
}

/* ---------- photos: the worlds as a grid of albums ---------- */

#define GAL_R ((rect_t){12, 36, 296, 168})
#define GAL_COLS 3
#define GAL_W 94
#define GAL_H 104
#define GAL_PH 70

static int mig_slot;                       /* a world whose wall is open only to take its preview */
static uint8_t mig_tried;                  /* (a bit per world, once each) */

/* Worlds photographed before previews existed get theirs: open the wall for a frame, which grabs it, and come back. */
static void gallery_migrate(void)
{
    for (int k = 0; k < nshown; k++) {
        int i = shown[k];
        if (!gal_n[i] || photo_has_thumb(i) || (mig_tried >> i & 1)) continue;
        mig_tried |= (uint8_t)(1 << i);
        mig_slot = i;
        title_photos(i, false);
        if (scr != SC_PHOTOS) mig_slot = 0;
        return;
    }
}

static void gallery_update(const input_t *in, int dx, int dy)
{
    (void)dy;
    gallery_migrate();
    if (mig_slot) return;
    if (nshown) { cur += dx; if (cur < 0) cur = 0; if (cur >= nshown) cur = nshown - 1; }
    if ((in->pressed & BTN_A) && cur < nshown && gal_n[shown[cur]]) { sfx(SFX_OK); title_photos(shown[cur], true); return; }
    if (in->pressed & (BTN_B | BTN_START | BTN_SELECT)) { sfx(SFX_BACK); menu_pop(); }
}

static void draw_gallery(uint16_t *fb)
{
    rect_t r = GAL_R;
    kit_panel(fb, r);
    kit_text_c(fb, r, r.y + 8, "PHOTOS", K_TITLE);
    if (!nshown) kit_text_c(fb, r, r.y + 60, "NO WORLDS YET", K_MUTED);
    int x0 = r.x + (r.w - (nshown * GAL_W + (nshown - 1) * 4)) / 2;
    for (int k = 0; k < nshown; k++) {
        int i = shown[k], x = x0 + k * (GAL_W + 4), y = r.y + 30;
        bool sel = k == cur;
        kit_tile(fb, (rect_t){x, y, GAL_W, GAL_H}, sel ? KT_ON : KT_IDLE);
        rect_t pic = {x + 4, y + 4, GAL_W - 8, GAL_PH};
        kit_landscape(fb, pic, slot_m[i].seed, !gal_n[i]);
        char t[16];
        if (gal_n[i]) ui_fmt(t, sizeof t, "%u", gal_n[i]); else ui_fmt(t, sizeof t, "-");
        if (gal_n[i] && photo_thumb(i, fb, pic.x, pic.y)) kit_badge(fb, pic, t, K_TEXT, 2);   /* its newest photo, the count in the corner */
        else kit_text_cs(fb, pic.x, pic.w, y + 30, t, K_TEXT, 3);
        char w[9];
        world_label(i, w);
        kit_text_cs(fb, x, GAL_W, y + 82, w, sel ? K_TEXT : K_MUTED, kit_width(w) <= GAL_W - 6 ? 2 : 1);
    }
    if (nshown && cur < nshown && !gal_n[shown[cur]]) kit_text_c(fb, r, r.y + 142, "TAKE SOME: PAUSE > CAMERA", K_MUTED);
    else kit_text_c(fb, r, r.y + 142, HINT("A: OPEN   B: BACK", "SPACE: OPEN   ESC: BACK"), K_MUTED);
}

/* ---------- wardrobe ---------- */

#define WARD_R ((rect_t){12, 30, 296, 180})

static void draw_wardrobe(uint16_t *fb)
{
    rect_t r = WARD_R;
    const char *t;
    int n = build_options(&t);
    kit_panel(fb, r);
    kit_text(fb, r.x + 10, r.y + 8, t, K_TITLE);
    for (int i = 0; i < n; i++) {
        int y = r.y + 34 + i * 24;
        if (i == cur) kit_row(fb, r.x + 6, y - 3, 120, 20);
        kit_text(fb, r.x + 10, y, opt[i], i == cur ? K_TEXT : K_MUTED);
    }
    /* the one picked, wearing it */
    int bx = r.x + 132, by = r.y + 30, hat = -1;
    kit_stage(fb, (rect_t){bx, by, 154, 114});
    if (cur == 0) { hat = S.hat; draw_creature(fb, bx + 61, by + 22, 4, 0, hat, false); }
    else if (cur <= npets()) {
        const pet_t *pt = &M.pets[pet_of_row(cur)];
        hat = pt->hat;
        if (pt->type == MOB_BOAR) draw_creature(fb, bx + 41, by + 46, 6, MOB_BOAR, hat, false);
        else draw_creature(fb, bx + 53, by + 40, 6, pt->type, hat, false);
    }
    if (hat >= 0) {
        kit_text_cs(fb, bx, 154, by + 94, hat_name[hat], K_TEXT, 2);
    }
    kit_footer(fb, r, r.y + r.h - 32, HINT("LEFT / RIGHT: CHANGE HAT", "ARROWS: CHANGE HAT"), true, HINT("B: BACK", "ESC: BACK"));
}

/* ---------- API ---------- */

rect_t menu_rect(void)
{
    if (scr == SC_INV) return (rect_t){INV_X, INV_Y, INV_W, INV_H};
    if (scr == SC_GOALS || scr == SC_KEEP) return GOALS_R;
    if (scr == SC_ALBUM) return ALBUM_R;
    if (scr == SC_ENTRY) return ENTRY_R;
    if (scr == SC_NAMES) return NP_R;
    if (scr == SC_GALLERY) return GAL_R;
    if (scr == SC_WARDROBE) return WARD_R;
    if (scr == SC_PLACES) return places_rect();
    if (menu_shows_view()) return photo_rect();
    return list_rect();
}

void menu_update(const input_t *in)
{
    int dx, dy;
    if (open_t) open_t--;
    if (scr == SC_CAMERA) { photo_update(in, 0, 0); return; }   /* moves while held: no key repeat */
    nav(in, &dx, &dy);
    if (scr == SC_PHOTOS && mig_slot) { mig_slot = 0; photos_leave(); return; }   /* drawn once: that was its preview */
    if (scr == SC_PHOTOS) { photo_update(in, dx, dy); return; }
    if (scr == SC_INV) { inv_update(in, dx, dy); return; }
    if (scr == SC_ENTRY) { entry_update(in, dx, dy); return; }
    if (scr == SC_NAMES) { names_update(in, dy); return; }
    if (scr == SC_GALLERY) { gallery_update(in, dx, dy); return; }
    if (scr == SC_ALBUM) { album_update(in, dx, dy); return; }
    if (scr == SC_PLACES) { places_update(in, dx, dy); return; }
    if (scr == SC_GOALS) { goals_update(in, dy); return; }
    if (scr == SC_KEEP) { keep_found_update(in, dy); return; }
    const char *t;
    int n = build_options(&t);
    cur += dy;
    if (cur < 0) cur = n - 1;
    if (cur >= n) cur = 0;
    if (scr == SC_WARDROBE && dx && cur < n - 1) { wardrobe_change(cur, dx); return; }
    if (in->pressed & BTN_A) { list_select(cur); return; }
    if (scr == SC_SLOTS && (in->pressed & BTN_SELECT) && cur < nshown) {
        menu_push(SC_DELETE, shown[cur]);
        return;
    }
    if (scr == SC_SLOTS && (in->pressed & BTN_Y)) {
        if (new_row()) { sfx(SFX_OK); new_world(); }
        else sfx(SFX_NO);
        return;
    }
    if (scr == SC_SLOTS && (in->pressed & BTN_X) && cur < nshown) {
        rename_open(shown[cur]);
        return;
    }
    if (in->pressed & (BTN_B | BTN_START)) list_back();
}

static void render_panel(uint16_t *fb);

void menu_render(uint16_t *fb)
{
    rect_t clip = ui_get_clip();
    if (scr == SC_PLAY) {                                  /* a panel closing: its middle, as it folds */
        if (!leave_t) return;
        scr = leave_scr; render_panel(fb); scr = SC_PLAY;
        return;
    }
    if (scr == SC_GOALS && tab_t) {                        /* a new tab wipes in from its side over the old */
        rect_t r = GOALS_R;
        int w = r.w * (TAB_WIPE + 1 - tab_t) / (TAB_WIPE + 1), t = goal_tab;
        rect_t in = {(int16_t)(tab_dir > 0 ? r.x + r.w - w : r.x), r.y, (int16_t)w, r.h};
        rect_t old = {(int16_t)(tab_dir > 0 ? r.x : r.x + w), r.y, (int16_t)(r.w - w), r.h};
        goal_tab = tab_from;
        ui_set_clip(rect_clip(clip, old)); if (!rect_empty(ui_get_clip())) render_panel(fb);
        goal_tab = t;
        ui_set_clip(rect_clip(clip, in)); if (!rect_empty(ui_get_clip())) render_panel(fb);
        ui_set_clip(clip);
        return;
    }
    render_panel(fb);
}

static void render_panel(uint16_t *fb)
{
    if (scr == SC_INV) { draw_inv(fb); return; }
    if (scr == SC_GOALS) { draw_goals(fb); return; }
    if (scr == SC_KEEP) { draw_keep_found(fb); return; }
    if (scr == SC_ALBUM) { draw_album(fb); return; }
    if (scr == SC_ENTRY) { draw_entry(fb); return; }
    if (scr == SC_NAMES) { draw_names(fb); return; }
    if (scr == SC_GALLERY) { draw_gallery(fb); return; }
    if (scr == SC_WARDROBE) { draw_wardrobe(fb); return; }
    if (scr == SC_PLACES) { places_render(fb); return; }
    if (menu_shows_view()) { photo_render(fb); return; }
    const char *t;
    int n = build_options(&t);
    rect_t r = list_rect();
    kit_panel(fb, r);
    int y = r.y + 8;
    if (t[0]) { kit_text_c(fb, r, y, t, K_TITLE); y += LINE + 2; }
    for (int i = 0; i < NINFO && info[i][0]; i++, y += 16) kit_text_c(fb, r, y, info[i], info_col[i]);
    if (info[0][0]) y += 4;
    if (foot[0]) kit_text_c(fb, r, r.y + r.h - 18, foot, K_MUTED);
    for (int i = 0; i < n; i++, y += LINE) {
        if (i == cur) kit_row(fb, r.x + 6, y - 2, r.w - 12, LINE - 1);
        kit_text_c(fb, r, y, opt[i], i == cur ? K_TEXT : K_MUTED);
    }
}

void menu_backdrop(uint16_t *fb)
{
    if (!on_title()) return;
    const char *t = GAME_TITLE, *sub = "A BLOCK WORLD IN YOUR POCKET";
    kit_logo(fb, 0, SCREEN_W, 14, t);
    kit_text_cs(fb, 0, SCREEN_W, 54, sub, K_TEXT, 2);
}

static uint32_t fnv(uint32_t h, const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 16777619u;
    return h;
}

/* Everything a panel shows: redraw it when this changes. */
uint32_t menu_sig(void)
{
    int v[16] = {ui_kbm, scr, cur, scroll, area, gx, gy, station, del_slot, nlist, (int)in_world, goal_tab, lt_sel, lt_top,
                 scr == SC_GOALS && goal_tab == TAB_LIGHTS ? (int)(P.x / 2) * 7 + (int)(P.z / 2) + (int)(P.yaw * 4) : 0, open_t};
    uint32_t h = fnv(2166136261u, v, sizeof v);
    h = fnv(h, &hand, sizeof hand);
    h = fnv(h, &trashed, sizeof trashed);
    h = (h ^ (uint32_t)(tab_t | leave_t << 4)) * 16777619u;
    if (scr == SC_INV) for (int i = 0; i < INV_N; i++) h = (h ^ (uint32_t)slot_pop(i)) * 16777619u;
    h = fnv(h, &S, sizeof S);
    h = fnv(h, &M.goals, sizeof M.goals);
    h = fnv(h, &M.gifts, 8 + sizeof M.lit + sizeof M.golden);
    h = (h ^ wonders_sig()) * 16777619u;
    h = fnv(h, lt_rows, sizeof lt_rows);
    h = fnv(h, M.req, sizeof M.req);
    h = fnv(h, &M.req_done, sizeof M.req_done);
    h = fnv(h, &rq_sel, sizeof rq_sel);
    h = fnv(h, &kf_sel, sizeof kf_sel);
    h = fnv(h, &kf_x, sizeof kf_x);
    h = fnv(h, &kp_sel, sizeof kp_sel);
    h = (h ^ (uint32_t)keeps_n()) * 16777619u;
    h = fnv(h, &kf_state, sizeof kf_state);
    if (scr == SC_KEEP || (scr == SC_GOALS && goal_tab == TAB_KEEPS)) {   /* the works, the network, the marches */
        for (int i = 0; i < KEEPS_ALL; i++) { const keep_t *k = keep_get(i); int v = k ? k->work + 4 * (k->kind + 1) : 0; h = fnv(h, &v, sizeof v); }
        for (int r = 0; r < NKR + NPROD; r++) { int v = r < NKR ? keep_have(r) : net_have(r); h = fnv(h, &v, sizeof v); }
        int v[3] = {marches_rows(), marches_claimed(), (int)M.day};
        h = fnv(h, v, sizeof v);
        for (int i = MAX_KEEPS; i < KEEPS_ALL; i += 4) if (keep_get(i)) h = fnv(h, march_store_of(i - MAX_KEEPS), (NKR + NPROD) * sizeof(uint16_t));
    }
    h = fnv(h, &lt_n, sizeof lt_n);
    for (int i = 0; i < lt_nnear; i++) h = fnv(h, &lt_near[i].cx, 4);
    h = fnv(h, M.pets, sizeof M.pets);
    h = fnv(h, P.inv, sizeof P.inv);
    h = fnv(h, &E, sizeof E);
    h = fnv(h, &NP, sizeof NP);
    h = fnv(h, race_msg, sizeof race_msg);
    h = fnv(h, &chosen_seed, sizeof chosen_seed);
    h = fnv(h, gal_n, sizeof gal_n);
    h = fnv(h, new_name, sizeof new_name);
    h = (h ^ photo_sig()) * 16777619u;
    h = (h ^ places_sig()) * 16777619u;
    if (scr == SC_GOALS && goal_tab == TAB_PLAN) h = (h ^ plan_sig()) * 16777619u;
    for (int i = 1; i < SVC_SLOTS; i++) h = (h ^ (slot_ok[i] ? slot_m[i].day + 7u * slot_m[i].mode : 0xFFu)) * 16777619u;
    return h;
}

size_t menus_ram(void)
{
    return sizeof hand + sizeof trashed + sizeof st_cur + sizeof slot_m + sizeof slot_ok + sizeof shown + sizeof list + sizeof opt + sizeof info + sizeof E +
           sizeof stack + sizeof gal_n + sizeof race_msg + sizeof info_col + sizeof wait_crops * 2 + sizeof NP + 64;
}
