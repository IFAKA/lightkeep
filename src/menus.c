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
#include "menus_int.h"

int scr = SC_TITLE;
int cur, scroll, area, gx, gy, station, del_slot;
static bool bye_q2;                                       /* the goodbye card's second question is up */
static bool quit_bare;                                     /* the pause quit's save was refused: its row now leaves without saving */
static struct { int8_t scr, cur; } stack[8];
static int nst;
slot_t hand;                        /* the stack carried by the inventory cursor */
int hand_from = -1;
slot_t trashed;                     /* the last thing trashed: Q on an empty slot brings it back */
int8_t st_cur[3];                   /* each station's last recipe (the recipe, so one learned since does not move it) */
static meta_t slot_m[SVC_SLOTS];
static bool slot_ok[SVC_SLOTS];
static int shown[SVC_SLOTS], nshown;       /* saved worlds in list order */
static uint16_t gal_n[SVC_SLOTS];          /* the title's PHOTOS: each world's photos */
static int rep_t, rep_dir;
int rename_slot = -1;              /* the world being renamed from CHOOSE A WORLD, else -1 */
char new_name[8];                   /* the name of the world being made, space padded */
#ifdef LK_DEV_MENU
#define MODE_ROWS 2                        /* the new-world screen: START, START CREATIVE (a developer build only) */
#else
#define MODE_ROWS 1                        /* START: the game is one loop, no creative choice (DESIGN.md) */
#endif
int list[64], nlist;                /* recipes (or creative items) shown */
char race_msg[32];                  /* the answer of "check a friend's time" */
static int wait_crops, wait_saplings;      /* growing in the world when the goodbye card opened */
static int gift_k;                         /* SC_GIFT: which gift */
int goal_tab = TAB_PLAN;           /* the screen remembers its tab; PLAN once every goal is done */
int ngifts(void) { int n = 0; for (int k = 0; k < NWK; k++) n += has_gift(k); return n; }

entry_t E;

names_t NP;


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
    if (CREATIVE()) {
        for (int id = 1; id < NITEM && nlist < 64; id++)
            if ((items[id].kind == K_BLOCK && id != CHEST_OPEN && id != BEDROCK && !(id >= BED_NX && id <= BED_NZ) && id != LIGHT && id != GOLDLIGHT && id != LIT) || id == I_PICK3 ||
                id == I_SWORD3 || id == I_HOE || id == I_WATER_BUCKET || id == I_SEEDS || id == I_BREAD || id == I_APPLE || id == I_MUSHROOM || id == I_ROD)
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
    if (s == SC_WARDROBE) cur = arg;                       /* from a pet just named: its row */
    if (s == SC_GOALS && arg > 0) towns_focus(arg - 1);    /* a town's beacon: its job */
    else if (s == SC_GOALS) {                              /* every goal done: the player's plan is the first thing */
        if (goal_tab >= NTAB_SHOWN) goal_tab = TAB_PLAN;   /* KEEPER: the goal list and the pets' tab are cut */
        if (goal_tab == TAB_PLAN) plan_tab_open();
    }
    if (s == SC_PAUSE) quit_bare = false;
#ifdef LK_HOTEL
    if (hotel_screen(s)) hotel_screen_enter(s, arg);
#endif
    if (s == SC_BYE) bye_q2 = false;
    if (s == SC_BYE || s == SC_REST) { world_waiting(&wait_crops, &wait_saplings); toast_clear(); alloc_choose(wait_crops, wait_saplings); }
    if (s == SC_INV) {
        station = arg; area = 0; gx = P.sel; gy = 3;
        build_list();
        if (!CREATIVE()) { cur = 0; for (int k = 0; k < nlist; k++) if (list[k] == st_cur[station]) cur = k; }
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
static int leave_t, leave_scr;
int tab_t, tab_from, tab_dir;

void close_menu(void)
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

bool naming(void) { return E.kind == E_PET_NAME || E.kind == E_MARK_NAME || E.kind == E_WORLD_NAME || E.kind == E_PLAN_NAME; }
int typed_n(void) { int n = 0; while (n < E.len && E.buf[n]) n++; return n; }   /* names: the letters so far */

/* Names: the grey letter the empty slot starts at: the completion's, else the likeliest after the last one. */
char proposal(void)
{
    int n = typed_n();
    return E.ghost[0] ? E.ghost[n] : words_next(n ? E.buf[n - 1] : ' ');
}

void entry_refresh(void)            /* names: what the letters so far complete to */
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
enum { PA_RESUME, PA_GOALS, PA_PLACES, PA_ALBUM, PA_WARDROBE, PA_PHOTOS, PA_SETTINGS, PA_QUIT, PA_NOTEBOOK, PA_CONTROLS };
static int8_t pause_act[LIST_N];           /* what each pause row does (no camera in the race) */

static const uint8_t limit_steps[6] = {0, 30, 45, 60, 90, 120};

static void mmss(char *b, int n, uint32_t frames)
{
    unsigned s = frames / TARGET_FPS;
    ui_fmt(b, n, "%02u:%02u", s / 60 % 100, s % 60);
}

int npets(void) { int n = 0; for (int p = 0; p < MAX_PETS; p++) n += M.pets[p].type != 0; return n; }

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
    LINE_IF(SES.lit, "YOU LIT %u WONDER%s", SES.lit, plural(SES.lit));
    LINE_IF(SES.star_found, "YOU FOUND THE FALLEN STAR");
    LINE_IF(SES.gift_found, "YOU FOUND A PRESENT");
    LINE_IF(SES.travels, "YOU FAST-TRAVELLED %u TIME%s", SES.travels, plural(SES.travels));
    LINE_IF(SES.asked, "%u PHOTO%s YOUR PETS LOVED", SES.asked, plural(SES.asked));
    LINE_IF(SES.finds, "%u NEW FIND%s (%d/%d)", SES.finds, plural(SES.finds), album_count(), nalbum);
    int d = SES.dressed;
    if (d >= 0 && M.pets[d].type) pet_name(&M.pets[d], nm);
    LINE_IF(d >= 0 && M.pets[d].type && M.pets[d].hat, "%s WORE THE %s", nm, hat_name[M.pets[d].hat]);
    LINE_IF(SES.seeds, "YOU PLANTED %u SEED%s", SES.seeds, plural(SES.seeds));
    LINE_IF(SES.saplings, "YOU PLANTED %u SAPLING%s", SES.saplings, plural(SES.saplings));
    LINE_IF(SES.photos, "%u PHOTO%s TAKEN", SES.photos, plural(SES.photos));
    LINE_IF(SES.kills, "%u HUNTER%s DEFEATED", SES.kills, plural(SES.kills));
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
    else if (wonders_next(&nw)) ui_fmt(info[k++], 40, "THE NEXT WONDER: A %s", wonder_name[nw.kind]);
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
#ifdef LK_HOTEL
        ui_fmt(opt[n++], 32, "ENTER");                     /* HOTEL: the calm title (hotel_saved: the one in the slot, else a new one) */
        if (hotel_saved(HOTEL_SLOT)) ui_fmt(opt[n++], 32, "NEW HOTEL");
        ui_fmt(opt[n++], 32, "SETTINGS");
        ui_fmt(opt[n++], 32, "CONTROLS");
        break;
#endif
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
        if (cur < nshown) ui_fmt(info[0], 40, "DAY %u %s", slot_m[shown[cur]].day, IS_CREATIVE(slot_m[shown[cur]].mode) ? "CREATIVE" : "SURVIVAL");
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
        ui_fmt(opt[n++], 32, "START");
#ifdef LK_DEV_MENU
        ui_fmt(opt[n++], 32, "START CREATIVE");
#endif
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
        ui_fmt(info[0], 40, cur == 0 ? "GATHER, CRAFT, SURVIVE" : MODE_ROWS > 1 && cur == 1 ? "BUILD ANYTHING, FLY" :
                            cur == MODE_ROWS ? "WHAT THE WORLD IS CALLED" : cur == MODE_ROWS + 1 ? "SAME CODE = SAME WORLD" : "");
        break;
    case SC_DELETE:
        *title = "DELETE THIS WORLD?";
        ui_fmt(opt[n++], 32, "NO");
        { char w[9]; world_label(del_slot, w); ui_fmt(opt[n++], 32, "YES, DELETE %s", w); }
        ui_fmt(info[0], 40, "THIS CANNOT BE UNDONE");
        break;
    case SC_SETTINGS:
        *title = "SETTINGS";
#ifdef LK_HOTEL                                            /* HOTEL: only what a hotel has (no monsters setting, no seasons, no moving title) */
        ui_fmt(opt[n++], 32, "MUSIC: %s", audio_level_name(S.music));
        ui_fmt(opt[n++], 32, "SOUND: %s", audio_level_name(S.sound));
        ui_fmt(opt[n++], 32, "VIEW MOTION: %s", S.motion ? "CALM" : "FULL");
        ui_fmt(opt[n++], 32, "PARENTS");
        ui_fmt(opt[n++], 32, "BACK");
        if (cur == 2) ui_fmt(info[0], 40, S.motion ? "NO SWAY: EASIER ON SOME EYES" : "THE STEP'S BOB AND SWAY");
        if (cur == 3) ui_fmt(info[0], 40, S.pin ? "NEEDS THE PARENT PIN" : "PLAY TIME LIMIT, PIN");
        break;
#endif
        ui_fmt(opt[n++], 32, "MUSIC: %s", audio_level_name(S.music));
        ui_fmt(opt[n++], 32, "SOUND: %s", audio_level_name(S.sound));
        ui_fmt(opt[n++], 32, "MONSTERS: %s", S.nights == NIGHTS_GENTLE ? "GENTLE" : S.nights == NIGHTS_NORMAL ? "NORMAL" : "OFF");
        ui_fmt(opt[n++], 32, "TITLE VIEW: %s", S.still_title ? "STILL" : "MOVING");
        ui_fmt(opt[n++], 32, "VIEW MOTION: %s", S.motion ? "CALM" : "FULL");
        ui_fmt(opt[n++], 32, "SEASONS: %s", S.seasons == SEASONS_NORTH ? "NORTH" : S.seasons == SEASONS_SOUTH ? "SOUTH" : "OFF");
        ui_fmt(opt[n++], 32, "PARENTS");
        ui_fmt(opt[n++], 32, "BACK");
        if (cur == 2) ui_fmt(info[0], 40, S.nights == NIGHTS_GENTLE ? "SOFTER BITES, SLOWER HUNGER" :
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
#ifdef LK_HOTEL                                            /* HOTEL: no grave, so no ON DEATH row */
        ui_fmt(opt[n++], 32, S.pin ? "CHANGE THE PIN" : "SET A PIN");
        ui_fmt(opt[n++], 32, "BACK");
        ui_fmt(info[0], 40, "PLAYED TODAY: %u MIN", (S.play_day == svc_today() ? S.play_secs : 0) / 60);
        ui_fmt(info[1], 40, "AT THE LIMIT IT SAVES");
        ui_fmt(info[2], 40, "AND RESTS UNTIL TOMORROW");
        if (!S.pin) ui_fmt(info[3], 40, "SET A PIN TO LOCK THIS");
        break;
#endif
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
#ifdef LK_HOTEL                                            /* HOTEL: continue, the notebook, settings, leave */
        pause_act[n] = PA_RESUME; ui_fmt(opt[n++], 32, "CONTINUE");
        pause_act[n] = PA_NOTEBOOK; ui_fmt(opt[n++], 32, "NOTEBOOK");
        pause_act[n] = PA_SETTINGS; ui_fmt(opt[n++], 32, "SETTINGS");
        pause_act[n] = PA_CONTROLS; ui_fmt(opt[n++], 32, "CONTROLS");
        pause_act[n] = PA_QUIT; ui_fmt(opt[n++], 32, "LEAVE");
        break;
#endif
        pause_act[n] = PA_RESUME; ui_fmt(opt[n++], 32, "RESUME");
        pause_act[n] = PA_GOALS; ui_fmt(opt[n++], 32, "PLAN");   /* the plan and the lights (no lists) */
        pause_act[n] = PA_PLACES; ui_fmt(opt[n++], 32, "PLACES");
        if (cur_slot > 0) {                /* photos live in the world's save */
            pause_act[n] = PA_PHOTOS;      /* one row for the camera and the photos: none yet opens the camera */
            if (photos_count()) ui_fmt(opt[n++], 32, "PHOTOS  %d", photos_count());
            else ui_fmt(opt[n++], 32, "CAMERA");
        }
        pause_act[n] = PA_SETTINGS; ui_fmt(opt[n++], 32, "SETTINGS");
        pause_act[n] = PA_QUIT; ui_fmt(opt[n++], 32, cur_slot <= 0 ? "QUIT" : quit_bare ? "QUIT WITHOUT SAVING" : "SAVE AND QUIT");
        if (quit_bare) ui_fmt(info[2], 40, "COULD NOT SAVE: FREE SPACE");
        ui_fmt(info[0], 40, "DAY %u - %s - %s", M.day, M.mode == MODE_DAILY ? "RACE" :
                 CREATIVE() ? "CREATIVE" : "SURVIVAL", season_name[season_now()]);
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
        ui_fmt(opt[n++], 32, "WAKE UP");
        ui_fmt(info[0], 40, "%s", death_line(0));
        ui_fmt(info[1], 40, "%s", death_line(1));
        ui_fmt(info[2], 40, "%s", death_line(2));
        break;
    case SC_END:
        *title = "THE BEACON IS LIT!";
        ui_fmt(opt[n++], 32, "KEEP PLAYING");
        info_col[0] = K_TEXT;
        ui_fmt(info[0], 40, "YOUR HOME SHINES IN THE SKY");
        ui_fmt(info[1], 40, "DAYS: %u  MINED: %u  HUNTERS: %u", M.day, M.mined, M.kills);
        ui_fmt(info[2], 40, "WONDERS LIT: %u  GIFTS: %d/%d", M.lit, ngifts(), NWK);
        info_col[3] = K_INFO;
        if (ngifts() < NWK) ui_fmt(info[3], 40, "THE WONDERS HOLD MORE GIFTS");
        else ui_fmt(info[3], 40, "EVERY GIFT IS YOURS. WELL DONE!");
        break;
    case SC_GIFT: {
        *title = "A GIFT FROM THE WONDER!";
        ui_fmt(opt[n++], 32, "OK");
        info_col[0] = K_TITLE; ui_fmt(info[0], 40, "%s", gift_name[gift_k]);
        info_col[1] = K_TEXT;  ui_fmt(info[1], 40, "%s", gift_how[gift_k][0]);
        info_col[2] = K_TEXT;  ui_fmt(info[2], 40, "%s", gift_how[gift_k][1]);
        ui_fmt(info[3], 40, "WONDERS LIT: %u   GIFTS: %d/%d", M.lit, ngifts(), NWK);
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
    case SC_SEEYA:                                     /* after a quit: the world is saved, the title waits one press away */
        *title = "SEE YOU SOON!";
        ui_fmt(opt[n++], 32, "OK");
        ui_fmt(info[0], 40, "YOUR WORLD IS SAVED");
        ui_fmt(info[1], 40, "THE LIGHT STAYS ON");
        break;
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
        *title = "FAST TRAVEL";
        char nm[24], wh[24];
        int nh = travel_hubs();
        for (int k = 0; k < nh && n < LIST_N - 1; k++) {
            travel_hub_text(k, nm, wh, sizeof nm);
            ui_fmt(opt[n++], 32, "%s  %s", nm, wh);
        }
        if (travel_keep() >= 0) ui_fmt(opt[n++], 32, "THIS TOWN'S JOB");
        ui_fmt(opt[n++], 32, "STAY HERE");
        ui_fmt(info[0], 40, "JUMP BETWEEN THE WONDERS YOU LIT");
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
        ui_fmt(opt[n++], 32, "I DIDN'T KNOW WHAT TO DO");   /* lost is not bored: the game failed to show the way */
        ui_fmt(info[day_card(0)], 40, "SAVED. ANY REASON? (OR JUST OK)");   /* one line, so six answers fit */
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
    if (scr == SC_SETTINGS && !ni) ni = 1;   /* the info line comes and goes with the row: keep its room, so the panel never resizes (a resize is a whole redraw) */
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
#ifdef LK_HOTEL
        if (play_time_up()) { menu_open(SC_REST, 0); break; }
        if (i == 0) { trail(TK_HOTELF, HF_ENTER); start_world_fade(HOTEL_SLOT, -1); }
        else if (i == 1 && hotel_saved(HOTEL_SLOT)) { trail(TK_HOTELF, HF_NEW); start_world_fade(HOTEL_SLOT, MODE_SURVIVAL); }
        else if (i == (hotel_saved(HOTEL_SLOT) ? 3 : 2)) menu_push(SC_CONTROLS, 0);
        else menu_push(SC_SETTINGS, 0);
        break;
#endif
        if (title_cont()) {                                /* the world played last, in one press */
            if (i == 0) { if (play_time_up()) menu_open(SC_REST, 0); else start_world_fade(shown[0], -1); break; }
            i--;
        }
        if (i == 0) { if (play_time_up()) menu_open(SC_REST, 0); else menu_push(SC_SLOTS, 0); }
        if (i == 1) menu_push(SC_GALLERY, 0);
        if (i == 2) menu_push(SC_SETTINGS, 0);
        break;
    case SC_SLOTS:
        if (i < nshown) start_world_fade(shown[i], -1);
        if (i == nshown && new_row()) new_world();
        if (i == nshown + new_row()) menu_pop();
        break;
    case SC_RACE:
        if (i == 0) start_world_fade(-1, MODE_DAILY);
        if (i == 1) entry_open(E_CHECK, 0);
        if (i == 2) menu_pop();
        break;
    case SC_MODE:
        if (i < MODE_ROWS) {
            memcpy(S.wname[del_slot], new_name, 8);   /* (start_world's deferred settings write saves the name) */
            start_world_fade(del_slot, i == 0 ? MODE_SURVIVAL : MODE_CREATIVE);   /* (i == 1 only in a LK_DEV_MENU build) */
        }
        if (i == MODE_ROWS) names_open(E_WORLD_NAME, 0);
        if (i == MODE_ROWS + 1) entry_open(E_WORLD_CODE, 0);
        if (i == MODE_ROWS + 2) menu_pop();
        break;
    case SC_DELETE:
        if (i == 1) { save_erase(del_slot); photos_erase(del_slot); memset(S.wname[del_slot], 0, 8); settings_save(); }
        menu_pop();
        break;
    case SC_SETTINGS:
#ifdef LK_HOTEL
        if (i == 0) S.music = audio_level_next(S.music);
        if (i == 1) { S.sound = audio_level_next(S.sound); sfx(SFX_OK); }
        if (i == 2) S.motion = !S.motion;
        if (i < 3) settings_save();
        if (i == 3) { if (S.pin) entry_open(E_PIN_UNLOCK, 0); else menu_push(SC_PARENT, 0); }
        if (i == 4) menu_pop();
        break;
#endif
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
#ifdef LK_HOTEL
        if (i == 1) entry_open(E_PIN_NEW, 0);
        if (i == 2) menu_pop();
        if (i != 0) break;
#endif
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
        case PA_NOTEBOOK: menu_push(SC_NOTEBOOK, 0); break;
        case PA_CONTROLS: menu_push(SC_CONTROLS, 0); break;
        case PA_QUIT:
#ifdef LK_HOTEL
            hotel_save_leaving(!hotel_roof());                  /* (LEAVE mid-night: the night is not counted, the load is lost like a catch's) */
            if (cur_slot > 0 && !save_now(true)) { hotel_save_leaving(false); sfx(SFX_NO); break; }
            quit_to_title_fade();                                /* (the flag stays until quit_to_title's save has been written) */
            break;
#endif
            if (cur_slot > 0) {
                if (quit_bare) trail(TK_SAVE, 2);                  /* the second press, the row says WITHOUT SAVING: leave */
                else if (!save_now(true)) { quit_bare = true; sfx(SFX_NO); break; }   /* refused: stay in the world; the row now quits bare */
                diary_end(DE_QUIT); menu_open(SC_BYE, 0);
            } else quit_to_title_fade();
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
        else if (i == travel_hubs() && travel_keep() >= 0) { int k = travel_keep(); close_menu(); menu_push(SC_GOALS, k + 1); }
        else close_menu();
        break;
    case SC_BYE:                                       /* row i is the answer: 0 OK (none), then DW_LATE.. (DS_ on the second) */
        if (bye_q2) { diary_struggle(i); quit_to_title_fade(); break; }
        diary_why(i);
        if (i && diary_struggled()) {                  /* (OK is a quick goodbye: no second card) */ bye_q2 = true; cur = scroll = 0; open_t = MENU_IN; }
        else quit_to_title_fade();
        break;
    case SC_DAILY: quit_to_title_fade(); break;
    case SC_SEEYA: menu_open(SC_TITLE, 0); break;
    case SC_REST:
        if (i == 0) { if (in_world) quit_to_title_fade(); else menu_open(SC_TITLE, 0); }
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
    case SC_BYE: quit_to_title_fade(); break;
    case SC_SEEYA: menu_open(SC_TITLE, 0); break;
    default: break;
    }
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
        else kit_text_cs(fb, pic.x, pic.w, y + 30, t, K_TEXT, 2);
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
    if (cur == 0) { hat = S.hat; draw_creature(fb, bx + 61, by + 22, 4, 0, NULL, hat, false); }
    else if (cur <= npets()) {
        const pet_t *pt = &M.pets[pet_of_row(cur)];
        hat = pt->hat;
        if (pt->type == MOB_BOAR) draw_creature(fb, bx + 41, by + 46, 6, MOB_BOAR, pt, hat, false);
        else draw_creature(fb, bx + 53, by + 40, 6, pt->type, pt, hat, false);
    }
    if (hat >= 0) {
        kit_text_cs(fb, bx, 154, by + 94, hat_name[hat], K_TEXT, 2);
    }
    kit_footer(fb, r, r.y + r.h - 32, HINT("LEFT / RIGHT: CHANGE HAT", "ARROWS: CHANGE HAT"), true, HINT("B: BACK", "ESC: BACK"));
}

/* ---------- API ---------- */

rect_t menu_rect(void)
{
#ifdef LK_HOTEL
    if (hotel_screen(scr)) return hotel_screen_rect(scr);
#endif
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

int menu_cursor(void) { return cur; }

void menu_update(const input_t *in)
{
    int dx, dy;
    if (open_t) open_t--;
#ifdef LK_HOTEL
    hotel_key_pick_take();                                 /* (a key 1..5 pressed under a menu is not kept for later) */
    if (hotel_toggle(scr, in)) return;                     /* the button that opened a screen closes it (before the screen reads its buttons) */
#endif
    if (scr == SC_CAMERA) { photo_update(in, 0, 0); return; }   /* moves while held: no key repeat */
    nav(in, &dx, &dy);
    if (scr == SC_PHOTOS && mig_slot) {                    /* drawn once, its world made: that was its preview */
        if (photos_loading()) return;                      /* (true on the frame it came in: that frame's draw grabs it) */
        mig_slot = 0; photos_leave(); return;
    }
    if (scr == SC_PHOTOS) { photo_update(in, dx, dy); return; }
#ifdef LK_HOTEL
    if (hotel_screen(scr)) { hotel_screen_update(scr, in, dx, dy); return; }
#endif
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
#ifdef LK_HOTEL
    if (hotel_screen(scr)) { hotel_screen_render(scr, fb); return; }
#endif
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
#ifdef LK_HOTEL
    kit_logo(fb, 0, SCREEN_W, 14, "HOTEL");                  /* HOTEL: the word, and nothing under it */
    return;
#endif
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
#ifdef LK_HOTEL
    h = (h ^ hotel_screen_sig()) * 16777619u;
#endif
    h = fnv(h, &hand, sizeof hand);
    h = fnv(h, &trashed, sizeof trashed);
    h = (h ^ (uint32_t)(tab_t | leave_t << 4)) * 16777619u;
    if (scr == SC_INV) for (int i = 0; i < INV_N; i++) h = (h ^ (uint32_t)slot_pop(i)) * 16777619u;
    h = fnv(h, &S, sizeof S);
    h = fnv(h, &M.goals, sizeof M.goals);
    h = fnv(h, &M.gifts, 8 + sizeof M.lit + sizeof M.golden);
    h = (h ^ wonders_sig()) * 16777619u;
    h = fnv(h, lt_rows, sizeof lt_rows);
    h = fnv(h, &kf_sel, sizeof kf_sel);
    h = fnv(h, &kf_top, sizeof kf_top);
    h = fnv(h, &kf_x, sizeof kf_x);
    h = fnv(h, &kp_sel, sizeof kp_sel);
    h = (h ^ (uint32_t)keeps_n()) * 16777619u;
    h = fnv(h, &kf_state, sizeof kf_state);
    if (scr == SC_KEEP || (scr == SC_GOALS && goal_tab == TAB_KEEPS)) {   /* the works, the network, the marches */
        for (int i = 0; i < KEEPS_ALL; i++) { const keep_t *k = keep_get(i); int v = k ? k->work + 4 * (k->kind + 1) + 64 * keep_hungry(i) : 0; h = fnv(h, &v, sizeof v); }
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
    if (scr == SC_GOALS && goal_tab == TAB_NIGHTS) { char l[13][48]; memset(l, 0, sizeof l); h = fnv(h, l, (size_t)dark_lines(l, 13) * 48); h = fnv(h, M.tame, sizeof M.tame); h = fnv(h, &nt_sel, sizeof nt_sel); }
    for (int i = 1; i < SVC_SLOTS; i++) h = (h ^ (slot_ok[i] ? slot_m[i].day + 7u * slot_m[i].mode : 0xFFu)) * 16777619u;
    return h;
}

size_t menus_ram(void)
{
    return sizeof hand + sizeof trashed + sizeof st_cur + sizeof slot_m + sizeof slot_ok + sizeof shown + sizeof list + sizeof opt + sizeof info + sizeof E +
           sizeof stack + sizeof gal_n + sizeof race_msg + sizeof info_col + sizeof wait_crops * 2 + sizeof NP + sizeof kf_top + 64;
}
