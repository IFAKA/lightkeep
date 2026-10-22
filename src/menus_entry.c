/*
 * menus_entry.c - letter entry (codes, names, PIN; names complete from words.c, a keyboard types
 * straight in) and the name ideas offered before anything is typed (SC_NAMES). Part of menus.c.
 */
#define KIT_SCREEN                          /* RGB and raw drawing are off limits here: see UI.md */
#include "kit.h"
#include "menus_int.h"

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
void entry_update(const input_t *in, int dx, int dy)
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


void draw_entry(uint16_t *fb)
{
    rect_t r = ENTRY_R;
    kit_panel(fb, r);
    static const char *const head[] = {"WORLD CODE", "NAME YOUR PET", "PARENT PIN", "NEW PARENT PIN",
                                       "FRIEND'S TIME + CODE", "PARENT PIN", "NAME THIS SPOT", "NAME YOUR WORLD", "MY PLAN, IN MY WORDS"};
    kit_text_c(fb, r, r.y + 8, head[E.kind], K_TITLE);
    if (E.kind == E_PET_NAME) {
        int t = M.pets[E.arg].type;
        draw_creature(fb, r.x + (r.w - (t == MOB_BOAR ? 48 : 32)) / 2, r.y + (t == MOB_BOAR ? 42 : 38), 4, t, &M.pets[E.arg], M.pets[E.arg].hat, false);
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

void rename_open(int slot)         /* a saved world's name: its ideas, from the world list */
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
        if (scr == SC_PLAY) {                  /* a new friend, named: its hat, the wardrobe on its row */
            int row = 1;
            for (int p = 0; p < NP.arg; p++) row += M.pets[p].type != 0;
            menu_push(SC_WARDROBE, row);
        }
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

void names_update(const input_t *in, int dy)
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

void draw_names(uint16_t *fb)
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
        draw_creature(fb, bx, r.y + 70, 4, p->type, p, p->hat, false);
    }
    const char *a = NP.sel == 1 ? "YOUR OWN NAME, UP TO 8 LETTERS" : NP.sel == 0 && NP.kind == E_PET_NAME ? "THE NAME IT HAS NOW" :
                    NP.kind == E_PET_NAME ? "A NAME FOR YOUR PET" : "A NAME FOR YOUR WORLD";
    const char *h = HINT("A: CHOOSE    R: NEW IDEAS", "SPACE: CHOOSE    R: NEW IDEAS");
    kit_text_c(fb, r, r.y + r.h - 40, a, K_INFO);
    kit_text_c(fb, r, r.y + r.h - 22, h, K_MUTED);
}

