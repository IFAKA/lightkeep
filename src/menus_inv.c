/*
 * menus_inv.c - the inventory and crafting screen (bag, hotbar, the recipes of a station). Part of menus.c.
 */
#define KIT_SCREEN                          /* RGB and raw drawing are off limits here: see UI.md */
#include "kit.h"
#include "menus_int.h"

/* ---------- inventory screen ---------- */

/* One grid from top to bottom, 9 columns: the recipes (3 rows shown), a line
   about the one under the cursor, the bag (3 rows) and the hotbar. Up / down
   go between them in the same column; Y or X (C or Z) toggles between the
   halves (the mouse wheel does not: a trackpad would flip them back and forth). */
#define CELL    22
#define RROWS   2                          /* recipe rows shown */
#define GRID_X  (INV_X + (INV_W - 9 * CELL) / 2)
#define REC_Y   (INV_Y + 24)                   /* under the title or the tabs */
#define INFO_Y  (INV_Y + 71)
#define INFO_H  17
#define GRID_Y  (INV_Y + 91)                   /* the hotbar ends at +183 */
#define FOOT_Y  (INV_Y + 187)                  /* two lines of hints */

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
    if (CREATIVE()) {
        int id = list[cur];
        inv_add(id, items[id].kind >= K_PICK ? 1 : 64);
        sfx(SFX_PICKUP);
        return;
    }
    int r = list[cur], made = 0;
    while (cur < nknown && can_craft(r) && inv_room(recipes[r].out) >= recipes[r].n && (all ? made < 64 : !made)) { craft(r); made++; }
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

void inv_update(const input_t *in, int dx, int dy)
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
    if (area == 0 && !CREATIVE()) st_cur[station] = (int8_t)list[cur];

    if (area == 0) {
        if (in->pressed & BTN_A) craft_some(false);
        if (in->pressed & BTN_R) craft_some(true);
        if (in->pressed & BTN_L && ntab) { inv_tab(); sfx(SFX_PICKUP); }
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
    return k < nknown && can_craft(list[k]) && inv_room(r->out) >= r->n;
}

/* A recipe's cell: what it can make now in a green frame (with how many it
   makes); the rest dimmed, frameless. */
static void rec_cell(uint16_t *fb, int x, int y, int k, bool hi)
{
    if (CREATIVE()) {
        slot_t s = {(uint8_t)list[k], 1, 0};
        kit_slot(fb, x, y, &s, hi);
        return;
    }
    const recipe_t *r = &recipes[list[k]];
    bool ok = k < nknown && can_craft(list[k]);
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
        if (CREATIVE()) { kit_text(fb, INV_X + 10, y + 4, items[list[cur]].name, K_TEXT); return; }
        const recipe_t *r = &recipes[list[cur]];
        bool ok = cur < nknown && can_craft(list[cur]), room = inv_room(r->out) >= r->n;
        char name[24];
        if (r->n > 1) ui_fmt(name, (int)sizeof name, "%d %s", r->n, items[r->out].name);
        else ui_fmt(name, (int)sizeof name, cur < nknown ? "%s" : "NEXT: %s", items[r->out].name);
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

void draw_inv(uint16_t *fb)
{
    kit_panel(fb, (rect_t){INV_X, INV_Y, INV_W, INV_H});
    const char *head = CREATIVE() ? "CREATIVE: TAKE ANYTHING" : station == ST_TABLE ? "CRAFTING TABLE" :
                       station == ST_FURNACE ? "FURNACE" : "INVENTORY";
    char top[16];                                          /* how many recipes can be made now, or how full the bag is */
    int used = 0, can = 0;
    for (int i = 0; i < INV_N; i++) used += P.inv[i].n > 0;
    if (area == 0 && !CREATIVE() && nlist) {
        for (int k = 0; k < nlist; k++) can += k < nknown && can_craft(list[k]);
        ui_fmt(top, (int)sizeof top, "CAN MAKE %d", can);
    } else ui_fmt(top, (int)sizeof top, "BAG %d/%d", used, INV_N);
    if (ntab) kit_tabs(fb, (rect_t){INV_X, INV_Y, INV_W, INV_H}, tab_name, ntab, tab_on);
    else kit_title(fb, (rect_t){INV_X, INV_Y, INV_W, INV_H}, head, top, area == 0 && can ? K_GOOD : used == INV_N ? K_BAD : K_MUTED);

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
    bool can_act = area == 1 || CREATIVE() || (nlist && rec_ok(cur));
    const char *act = area == 0 ? (CREATIVE() ? HINT("A: TAKE", "SPACE: TAKE") :
                                                            ntab ? HINT("A: CRAFT  R: ALL  L: TAB", "SPACE: CRAFT  R: ALL  Q: TAB") :
                                                                   HINT("A: CRAFT  R: ALL", "SPACE: CRAFT  R: ALL")) :
                                  HINT("A: MOVE  R: SORT  L: TRASH", "SPACE: MOVE  R: SORT  Q: TRASH");
    const char *go = !nlist ? HINT("B: CLOSE", "E: CLOSE") :
                     area == 0 ? HINT("Y: BAG   B: CLOSE", "C: BAG   E: CLOSE") :
                                 HINT("Y: RECIPES   B: CLOSE", "C: RECIPES   E: CLOSE");
    kit_footer(fb, (rect_t){INV_X, INV_Y, INV_W, INV_H}, FOOT_Y, act, can_act, go);
}

