/*
 * menus.c - every screen that is not the game itself: title, world slots,
 * today's race, new world (with a world code), delete, settings, parents,
 * pause, goals, name ideas, letter entry (codes, names, PIN;
 * names complete from words.c, a keyboard types straight in),
 * inventory + crafting, death, the ending, the race result and the rest
 * screen of the play-time limit.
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
static int rep_t, rep_dir;
int rename_slot = -1;              /* the world being renamed from CHOOSE A WORLD, else -1 */
char new_name[8];                   /* the name of the world being made, space padded */
#ifdef LK_DEV_MENU
#define MODE_ROWS 3                        /* the new-world screen: START, START CREATIVE (a developer build only), START BUILD */
#else
#define MODE_ROWS 2                        /* START, START BUILD */
#endif
int list[64], nlist, nknown;        /* recipes (or creative items) shown; from nknown on: the next tools, not craftable */
char race_msg[32];                  /* the answer of "check a friend's time" */
static int wait_crops, wait_saplings;      /* growing in the world when the goodbye card opened */

entry_t E;

names_t NP;


bool menu_in_game(void) { return in_world; }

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
void world_label(int slot, char *out)
{
    int n = 0;
    for (int i = 0; i < 8; i++) if (S.wname[slot][i]) out[n++] = S.wname[slot][i];
    while (n && out[n - 1] == ' ') n--;
    while (n && out[0] == ' ') { memmove(out, out + 1, (size_t)--n); }
    out[n] = 0;
    if (!n) ui_fmt(out, 9, "WORLD %d", slot);
}

static bool title_cont(void) { return nshown && shown[0] == S.last_slot; }   /* the title offers CONTINUE */

static int free_slot(void)
{
    for (int i = 1; i < SVC_SLOTS; i++) if (!slot_ok[i]) return i;
    return -1;
}

static int new_row(void) { return free_slot() > 0; }   /* the slots list shows NEW WORLD while a slot is free */

/* ---------- inventory lists ---------- */

/* Recipes over two rows are split into tabs (L turns them): tools and what is worn, then the basics, then paint. */
int ntab, tab_on;
const char *tab_name[3];
static int8_t tab;                          /* the group shown, kept between openings */
static int group_of(int r)
{
    int out = recipes[r].out;
    if (out >= PAINT0 && out < PAINT0 + 11) return 2;
    return items[out].kind >= K_PICK || out == I_BUCKET || out == I_RAFT ? 0 : 1;
}
static void split_tabs(void)
{
    static const char *const names[3] = {"TOOLS", "BASICS", "PAINT"};
    ntab = 0;
    if (nlist <= 18) return;
    int have = 0;
    for (int k = 0; k < nlist; k++) have |= 1 << group_of(list[k]);
    while (!(have >> tab & 1)) tab = (int8_t)((tab + 1) % 3);
    for (int g = 0; g < 3; g++) if (have >> g & 1) { if (g == tab) tab_on = ntab; tab_name[ntab++] = names[g]; }
    int n = 0, known = 0;
    for (int k = 0; k < nlist; k++) if (group_of(list[k]) == tab) { known += k < nknown; list[n++] = list[k]; }
    nlist = n;
    nknown = known;
}

static void build_list(void)
{
    nlist = ntab = 0;
    if (CREATIVE()) {
        for (int id = 1; id < NITEM && nlist < 64; id++)
            if ((items[id].kind == K_BLOCK && id != CHEST_OPEN && id != BEDROCK && !(id >= BED_NX && id <= BED_NZ)) || id == I_PICK3 ||
                id == I_SWORD3 || id == I_HOE || id == I_WATER_BUCKET || id == I_SEEDS || id == I_BREAD || id == I_APPLE || id == I_MUSHROOM || id == I_ROD)
                list[nlist++] = id;
        nknown = nlist;
        return;
    }
    for (int r = 0; r < nrecipes && nlist < 64; r++) {
        int st = recipes[r].station;
        if (!recipe_known(r)) continue;
        if ((station == ST_FURNACE) ? st == ST_FURNACE : st == ST_HAND || (station == ST_TABLE && st == ST_TABLE))
            list[nlist++] = r;
    }
    nknown = nlist;
    if (station == ST_FURNACE) return;
    /* Something to want: the pickaxe and the sword one tier above the best in the bag, last and greyed, with what each
     * needs. Shown even before any of it was found, and at no table: it cannot be made from this entry. */
    static const uint8_t ladder[2][4] = {{I_PICK1, I_PICK2, I_PICK3, I_PICK4}, {I_SWORD1, I_SWORD2, I_SWORD3, I_SWORD4}};
    for (int l = 0; l < 2; l++) {
        int t = 4;
        while (t > 0 && !inv_count(ladder[l][t - 1])) t--;
        for (int r = 0; t < 4 && r < nrecipes && nlist < 64; r++) {
            if (recipes[r].out != ladder[l][t]) continue;
            int k = 0;
            while (k < nknown && list[k] != r) k++;
            if (k == nknown) list[nlist++] = r;
        }
    }
    split_tabs();
}

/* ---------- opening and closing ---------- */

static int pop_t, pop_scr;                 /* a pop in the world: the screen left folds to its middle over MENU_OUT frames under the one come back to */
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
    pop_t = 0;
    scr = s;
    cur = scroll = 0;
    open_t = MENU_IN;
    if (s == SC_SLOTS || s == SC_TITLE) refresh_slots();
    if (s == SC_MODE || s == SC_DELETE) del_slot = arg;
    if (s == SC_MODE) { char d[9]; ui_fmt(d, sizeof d, "WORLD %d", arg); memset(new_name, ' ', 8); memcpy(new_name, d, strlen(d)); }
    if (s == SC_RACE) race_msg[0] = 0;
    if (s == SC_PAUSE) quit_bare = false;
    if (s == SC_BYE) bye_q2 = false;
    if (s == SC_BYE || s == SC_REST) { world_waiting(&wait_crops, &wait_saplings); toast_clear(); }
    if (s == SC_INV) {
        station = arg; area = 0; gx = P.sel; gy = 3;
        build_list();
        if (!CREATIVE()) { cur = 0; for (int k = 0; k < nlist; k++) if (list[k] == st_cur[station]) cur = k; }
        scroll = cur / 9 > 1 ? cur / 9 - 1 : 0;
        if (CREATIVE() ? !nlist : !nknown && !ntab) area = 1;
    }
}

void inv_tab(void)                          /* L among the recipes: the next tab */
{
    tab = (int8_t)((tab + 1) % 3);
    build_list();
    cur = scroll = 0;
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
#define POP_T 6
static int leave_t, leave_scr;

void close_menu(void)
{
    if (scr == SC_INV) put_hand_back();
    pop_t = 0;
    if (in_world) { leave_scr = scr; leave_t = MENU_OUT + 1; }   /* (ticked before it is first drawn) */
    scr = SC_PLAY;
    nst = 0;
}

void menu_tick(void)
{
    if (leave_t) leave_t--;
    if (pop_t) pop_t--;
}

rect_t menu_panel(void)
{
    if (scr != SC_PLAY) {
        rect_t r = menu_rect();
        if (pop_t) {                                       /* the screen just left, folding: its ring is given back over frames, not at once */
            int s0 = scr; scr = pop_scr; rect_t o = menu_rect(); scr = s0;
            int h = o.h * pop_t / (POP_T + 1);
            o.y = (int16_t)(o.y + (o.h - h) / 2); o.h = (int16_t)h;
            int x0 = o.x < r.x ? o.x : r.x, y0 = o.y < r.y ? o.y : r.y;
            int x1 = o.x + o.w > r.x + r.w ? o.x + o.w : r.x + r.w, y1 = o.y + o.h > r.y + r.h ? o.y + o.h : r.y + r.h;
            return (rect_t){(int16_t)x0, (int16_t)y0, (int16_t)(x1 - x0), (int16_t)(y1 - y0)};
        }
        if (!unfold || !open_t) return r;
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
    pop_scr = scr; pop_t = in_world ? POP_T : 0;
    scr = stack[nst].scr;
    cur = stack[nst].cur;
    scroll = 0;
    open_t = MENU_IN;
    unfold = false;
    if (scr == SC_SLOTS) refresh_slots();
}

bool naming(void) { return E.kind == E_PET_NAME || E.kind == E_MARK_NAME || E.kind == E_WORLD_NAME || E.kind == E_MY_NAME; }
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
    if (!naming() || E.kind == E_MY_NAME || n >= E.len) return;
    words_complete(E.kind, E.buf, n, E.alt, E.ghost, &c);
    if (c && E.alt >= c) { E.alt = 0; words_complete(E.kind, E.buf, n, 0, E.ghost, &c); }
    E.nalt = (int8_t)(c > 99 ? 99 : c);
}

void entry_open(int kind, int arg)
{
    memset(&E, 0, sizeof E);
    E.kind = (int8_t)kind; E.arg = (int8_t)arg;
    E.len = kind == E_WORLD_CODE ? 6 : kind == E_PET_NAME || kind == E_CHECK || kind == E_MARK_NAME || kind == E_WORLD_NAME || kind == E_MY_NAME ? 8 : 4;
    if (kind == E_WORLD_CODE) {
        if (chosen_seed) code_text(chosen_seed, 6, E.buf);
        else memcpy(E.buf, "AAAAAA", 6);
    }
    else if (kind == E_CHECK) memcpy(E.buf, "0000AAAA", 8);
    else if (kind == E_ROOM) memcpy(E.buf, "AAAA", 4);
    else if (kind == E_MY_NAME) { memcpy(E.buf, S.pname, 8); for (int i = 7; i >= 0 && (E.buf[i] == ' ' || !E.buf[i]); i--) E.buf[i] = 0; E.pos = (int8_t)(typed_n() < 8 ? typed_n() : 7); }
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
enum { PA_RESUME, PA_PLACES, PA_SETTINGS, PA_QUIT, PA_PLAYERS };
static int8_t pause_act[LIST_N];           /* what each pause row does */

static const uint8_t limit_steps[6] = {0, 30, 45, 60, 90, 120};

static void mmss(char *b, int n, uint32_t frames)
{
    unsigned s = frames / TARGET_FPS;
    ui_fmt(b, n, "%02u:%02u", s / 60 % 100, s % 60);
}

int npets(void) { int n = 0; for (int p = 0; p < MAX_PETS; p++) n += M.pets[p].type != 0; return n; }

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
    static const char *const won[3] = {"WALL STOPPED THE RABBITS", "WALL STOPPED THE BOARS", "LIGHT KEPT THE OWL OFF"};
    for (int s = 2; s >= 0; s--) LINE_IF(k < k0 + 2 && mobs_raid_day(s), "DAY %u: %s", (unsigned)mobs_raid_day(s), won[s]);
    LINE_IF(SES.tamed >= 0 && M.pets[SES.tamed].type, "NEW PET: %s", nm);
    LINE_IF(SES.star_found, "YOU FOUND THE FALLEN STAR");
    LINE_IF(SES.gift_found, "YOU FOUND A PRESENT");
    LINE_IF(SES.seeds, "YOU PLANTED %u SEED%s", SES.seeds, plural(SES.seeds));
    LINE_IF(SES.saplings, "YOU PLANTED %u SAPLING%s", SES.saplings, plural(SES.saplings));
    LINE_IF(SES.kills, "%u HUNTER%s DEFEATED", SES.kills, plural(SES.kills));
    LINE_IF(SES.placed, "YOU BUILT WITH %u BLOCK%s", SES.placed, plural(SES.placed));
    LINE_IF(SES.mined, "YOU MINED %u BLOCK%s", SES.mined, plural(SES.mined));
    LINE_IF(k == k0, "A QUIET VISIT TO YOUR WORLD");
    #undef LINE_IF
    if (cur_slot <= 0) return k;                       /* the race world is not kept */
    int gx, gy, gz;
    info_col[k] = K_TITLE;
    if (M.star_on) ui_fmt(info[k++], 40, "A FALLEN STAR WAITS TO BE FOUND");
    else if (sky_gift_where(&gx, &gy, &gz)) ui_fmt(info[k++], 40, "A PRESENT WAITS TO BE FOUND");
    else if (wait_crops) ui_fmt(info[k++], 40, "TOMORROW YOUR WHEAT IS RIPE!");
    else if (wait_saplings) ui_fmt(info[k++], 40, wait_saplings > 1 ? "TOMORROW: NEW TREES!" : "TOMORROW: A NEW TREE!");
    else ui_fmt(info[k++], 40, "YOUR WORLD WILL BE WAITING");
    return k;
}

#ifdef LK_COOP
static int me_rows(char opt[][32], int n)   /* who you are to a friend: name and hood */
{
    char nm[9];
    static const char *const hoods[HOOD_N] = {"BLUE", "RED", "GREEN", "YELLOW", "PURPLE", "WHITE"};
    name_text(nm, S.pname);
    ui_fmt(opt[n++], 32, "YOUR NAME: %s", nm[0] ? nm : "?");
    ui_fmt(opt[n++], 32, "HOOD: %s", hoods[S.hood % HOOD_N]);
    return n;
}
static void me_press(int row)              /* 0: the name, 1: the hood */
{
    if (row == 0) entry_open(E_MY_NAME, 0);
    else { S.hood = (uint8_t)((S.hood + 1) % HOOD_N); settings_save(); sfx(SFX_CLICK); }
}
#endif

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
#ifdef LK_COOP
        ui_fmt(opt[n++], 32, "JOIN A FRIEND");
#endif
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
        ui_fmt(opt[n++], 32, "START BUILD");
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
        ui_fmt(info[0], 40, cur == 0 ? "GATHER, CRAFT, SURVIVE" : cur == MODE_ROWS - 1 ? "FLAT LAND, FREE BLOCKS, FLY" :
                            MODE_ROWS > 2 && cur == 1 ? "BUILD ANYTHING, FLY" :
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
        pause_act[n] = PA_PLACES; ui_fmt(opt[n++], 32, "PLACES");
#ifdef LK_COOP
        pause_act[n] = PA_PLAYERS; ui_fmt(opt[n++], 32, "PLAY TOGETHER");
#endif
        pause_act[n] = PA_SETTINGS; ui_fmt(opt[n++], 32, "SETTINGS");
        pause_act[n] = PA_QUIT; ui_fmt(opt[n++], 32, cur_slot <= 0 ? "QUIT" : quit_bare ? "QUIT WITHOUT SAVING" : "SAVE AND QUIT");
        if (quit_bare) ui_fmt(info[2], 40, "COULD NOT SAVE: FREE SPACE");
        ui_fmt(info[0], 40, "DAY %u - %s - %s", M.day, M.mode == MODE_DAILY ? "RACE" :
                 M.mode == MODE_BUILD ? "BUILD" : CREATIVE() ? "CREATIVE" : "SURVIVAL", season_name[season_now()]);
        if (M.mode != MODE_DAILY) { code_text(M.seed, 6, t); ui_fmt(info[1], 40, "WORLD CODE: %s", t); }
        break;
#ifdef LK_COOP
    case SC_PLAYERS:
        *title = "PLAY TOGETHER";
        if (coop_mode() == COOP_OFF) {
            ui_fmt(opt[n++], 32, "OPEN TO FRIENDS");
            n = me_rows(opt, n);
            ui_fmt(info[0], 40, "A FRIEND ON YOUR WI-FI CAN JOIN");
        } else if (coop_asked()) {
            const char *who = coop_asker_name();
            ui_fmt(opt[n++], 32, "LET %s IN", strncmp(who, "NEW: ", 5) ? who : who + 5);   /* (NEW: is on the line above) */
            ui_fmt(opt[n++], 32, "SAY NO");
            ui_fmt(info[0], 40, "%s ASKS TO JOIN", coop_asker_name());
        } else {
            ui_fmt(opt[n++], 32, "FIGHT: %s", coop_fight() ? "YES" : "NO");
            if (coop_mode() == COOP_HOST) ui_fmt(opt[n++], 32, "CLOSE TO FRIENDS");
            if (coop_ping() < 0) ui_fmt(info[0], 40, "WAITING FOR A FRIEND");
            else ui_fmt(info[0], 40, "FRIEND HERE - PING %d MS", coop_ping());
            if (coop_ping() < 0 && coop_code()[0]) {
                ui_fmt(info[1], 40, "FAR AWAY? THEIR CODE: %s", coop_code());
                if (coop_relay_lost()) ui_fmt(info[2], 40, "NO ANSWER FROM THE SERVER");
            } else {
                ui_fmt(info[1], 40, "GIVE: BOTH USE ON EACH OTHER");
                ui_fmt(info[2], 40, "FIGHT NEEDS YES FROM BOTH");
            }
        }
        ui_fmt(opt[n++], 32, "BACK");
        break;
    case SC_JOIN:
        *title = "JOIN A FRIEND";
        if (coop_mode() == COOP_SEEK) for (int k = 0; k < coop_found(); k++) ui_fmt(opt[n++], 32, "JOIN %s", coop_found_name(k));
        if (coop_mode() == COOP_SEEK && coop_far()) ui_fmt(opt[n++], 32, "TYPE A CODE");
        n = me_rows(opt, n);
        ui_fmt(opt[n++], 32, "BACK");
        if (coop_mode() == COOP_WAIT) ui_fmt(info[0], 40, "WAITING FOR THEIR YES");
        else if (coop_mode() == COOP_OFF) ui_fmt(info[0], 40, "NOT CONNECTED. GO BACK AND TRY");
        else if (coop_relay_lost()) ui_fmt(info[0], 40, "NO ANSWER FROM THE SERVER");
        else if (!coop_found() && coop_code()[0]) ui_fmt(info[0], 40, "LOOKING FOR CODE %s...", coop_code());
        else if (!coop_found()) ui_fmt(info[0], 40, "LOOKING ON YOUR WI-FI...");
        ui_fmt(info[1], 40, "THEY PAUSE: OPEN TO FRIENDS");
        break;
#endif
    case SC_DEAD:
        *title = "YOU DIED";
        ui_fmt(opt[n++], 32, "WAKE UP");
        ui_fmt(info[0], 40, "%s", death_line(0));
        ui_fmt(info[1], 40, "%s", death_line(1));
        ui_fmt(info[2], 40, "%s", death_line(2));
        break;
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

static bool on_title(void) { return !in_world; }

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

static void new_world(void) { chosen_seed = 0; code_typed = false; menu_push(SC_MODE, free_slot()); }


static void list_select(int i)
{
    sfx(SFX_OK);
    switch (scr) {
    case SC_TITLE:
        if (title_cont()) {                                /* the world played last, in one press */
            if (i == 0) { if (play_time_up()) menu_open(SC_REST, 0); else start_world_fade(shown[0], -1); break; }
            i--;
        }
        if (i == 0) { if (play_time_up()) menu_open(SC_REST, 0); else menu_push(SC_SLOTS, 0); }
#ifdef LK_COOP
        if (i == 1) { coop_stop(); coop_seek(); menu_push(SC_JOIN, 0); }
        if (i == 2) menu_push(SC_SETTINGS, 0);
#else
        if (i == 1) menu_push(SC_SETTINGS, 0);
#endif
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
            start_world_fade(del_slot, i == 0 ? MODE_SURVIVAL : i == MODE_ROWS - 1 ? MODE_BUILD : MODE_CREATIVE);
        }
        if (i == MODE_ROWS) names_open(E_WORLD_NAME, 0);
        if (i == MODE_ROWS + 1) entry_open(E_WORLD_CODE, 0);
        if (i == MODE_ROWS + 2) menu_pop();
        break;
    case SC_DELETE:
        if (i == 1) { save_erase(del_slot); memset(S.wname[del_slot], 0, 8); settings_save(); }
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
        case PA_PLACES: places_open(); break;
#ifdef LK_COOP
        case PA_PLAYERS: menu_push(SC_PLAYERS, 0); break;
#endif
        case PA_SETTINGS: menu_push(SC_SETTINGS, 0); break;
        case PA_QUIT:
            if (cur_slot > 0) {
                if (quit_bare) trail(TK_SAVE, 2);                  /* the second press, the row says WITHOUT SAVING: leave */
                else if (!save_now(true)) { quit_bare = true; sfx(SFX_NO); break; }   /* refused: stay in the world; the row now quits bare */
                diary_end(DE_QUIT); menu_open(SC_BYE, 0);
            } else quit_to_title_fade();
            break;
        }
        break;
    case SC_DEAD: respawn(); break;
#ifdef LK_COOP
    case SC_PLAYERS:
        if (coop_mode() == COOP_OFF) {
            if (i == 0) { if (S.pname[0]) coop_open(); else entry_open(E_MY_NAME, 0); }   /* a friend sees a name: typed once */
            else if (i < 3) me_press(i - 1);
            else menu_pop();
        }
        else if (coop_asked()) { if (i < 2) coop_answer(i == 0); if (i == 0) close_menu(); else if (i == 2) menu_pop(); }
        else if (i == 0) coop_fight_toggle();
        else { if (i == 1 && coop_mode() == COOP_HOST) coop_stop(); else menu_pop(); }
        break;
    case SC_JOIN: {
        int f = coop_mode() == COOP_SEEK ? coop_found() : 0;
        if (i < f) { if (S.pname[0]) coop_ask(i); else entry_open(E_MY_NAME, 0); }
        else if (i == f && coop_mode() == COOP_SEEK && coop_far()) entry_open(E_ROOM, 0);
        else if (i - f - (coop_mode() == COOP_SEEK && coop_far()) < 2) me_press(i - f - (coop_mode() == COOP_SEEK && coop_far()));
        else { coop_stop(); menu_pop(); }
        break;
    }
#endif
    case SC_BYE:                                       /* row i is the answer: 0 OK (none), then DW_LATE.. (DS_ on the second) */
        if (bye_q2) { diary_struggle(i); quit_to_title_fade(); break; }
        diary_why(i);
        if (i && diary_struggled()) {                  /* (OK is a quick goodbye: no second card) */ bye_q2 = true; cur = scroll = 0; open_t = MENU_IN; }
        else quit_to_title_fade();
        break;
    case SC_DAILY: quit_to_title_fade(); break;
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
    case SC_SLOTS: case SC_RACE: case SC_MODE: case SC_DELETE: case SC_SETTINGS: case SC_PARENT: case SC_PLAYERS: case SC_JOIN:
#ifdef LK_COOP
        if (scr == SC_JOIN) coop_stop();
#endif
        menu_pop();
        break;
    case SC_PAUSE: close_menu(); break;
    case SC_BYE: quit_to_title_fade(); break;
    default: break;
    }
}

/* ---------- API ---------- */

rect_t menu_rect(void)
{
    if (scr == SC_INV) return (rect_t){INV_X, INV_Y, INV_W, INV_H};
    if (scr == SC_ENTRY) return ENTRY_R;
    if (scr == SC_NAMES) return NP_R;
    if (scr == SC_PLACES) return places_rect();
    return list_rect();
}

int menu_cursor(void) { return cur; }

void menu_update(const input_t *in)
{
    int dx, dy;
    if (open_t) open_t--;
    if (scr == SC_SEEYA) { if (in->pressed) menu_open(SC_TITLE, 0); return; }   /* after a quit: the wallpaper, any button leaves it */
    nav(in, &dx, &dy);
    if (scr == SC_INV) { inv_update(in, dx, dy); return; }
    if (scr == SC_ENTRY) { entry_update(in, dx, dy); return; }
    if (scr == SC_NAMES) { names_update(in, dy); return; }
    if (scr == SC_PLACES) { places_update(in, dx, dy); return; }
    const char *t;
    int n = build_options(&t);
    cur += dy;
    if (cur < 0) cur = n - 1;
    if (cur >= n) cur = 0;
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
    if (scr == SC_PLAY) {                                  /* a panel closing: its middle, as it folds */
        if (!leave_t) return;
        scr = leave_scr; render_panel(fb); scr = SC_PLAY;
        return;
    }
    if (pop_t) { int s0 = scr; scr = pop_scr; render_panel(fb); scr = s0; }
    render_panel(fb);
}

static void render_panel(uint16_t *fb)
{
    if (scr == SC_INV) { draw_inv(fb); return; }
    if (scr == SC_ENTRY) { draw_entry(fb); return; }
    if (scr == SC_NAMES) { draw_names(fb); return; }
    if (scr == SC_PLACES) { places_render(fb); return; }
    if (scr == SC_SEEYA) return;                           /* the wallpaper: the title's picture and logo, no panel */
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
    int v[16] = {ui_kbm, scr, cur, scroll, area, gx, gy, station, del_slot, nlist, (int)in_world, open_t, tab, ntab};
    uint32_t h = fnv(2166136261u, v, sizeof v);
    h = fnv(h, &hand, sizeof hand);
    h = fnv(h, &trashed, sizeof trashed);
    h = (h ^ (uint32_t)(leave_t << 4 | pop_t << 8)) * 16777619u;
    if (scr == SC_INV) for (int i = 0; i < INV_N; i++) h = (h ^ (uint32_t)slot_pop(i)) * 16777619u;
    h = fnv(h, &S, sizeof S);
    h = fnv(h, &M.goals, sizeof M.goals);
    h = fnv(h, M.pets, sizeof M.pets);
    h = fnv(h, P.inv, sizeof P.inv);
    h = fnv(h, &E, sizeof E);
    h = fnv(h, &NP, sizeof NP);
    h = fnv(h, race_msg, sizeof race_msg);
    h = fnv(h, &chosen_seed, sizeof chosen_seed);
#ifdef LK_COOP
    h ^= coop_menu_sig();
#endif
    h = fnv(h, new_name, sizeof new_name);
    h = (h ^ places_sig()) * 16777619u;
    for (int i = 1; i < SVC_SLOTS; i++) h = (h ^ (slot_ok[i] ? slot_m[i].day + 7u * slot_m[i].mode : 0xFFu)) * 16777619u;
    return h;
}

size_t menus_ram(void)
{
    return sizeof hand + sizeof trashed + sizeof st_cur + sizeof slot_m + sizeof slot_ok + sizeof shown + sizeof list + sizeof opt + sizeof info + sizeof E +
           sizeof stack + sizeof race_msg + sizeof info_col + sizeof wait_crops * 2 + sizeof NP + sizeof nknown + sizeof tab + sizeof ntab + sizeof tab_on + sizeof tab_name + 64;
}
