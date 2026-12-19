/*
 * menus_goals.c - the PLAN screen: the plan tab (and the goal list's drawing, held for the cut of step 4). Part of menus.c.
 * (The towns, wonders and nights tabs, the claim and the found screens are cut: PLAN 19.5 step 3.)
 */
#define KIT_SCREEN                          /* RGB and raw drawing are off limits here: see UI.md */
#include "kit.h"
#include "menus_int.h"

#define GOAL_ROWS 7
#define GOAL_STUCK_F (10u * 60 * TARGET_FPS)   /* play with no goal before the next one's how shows (Andersen et al. 2012: help in context, when needed) */

static void goals_tabs(uint16_t *fb, rect_t r)
{
    const char *labels[NTAB_SHOWN] = {plan_on() ? "PLAN *" : "PLAN"};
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

void draw_goals(uint16_t *fb)
{
    rect_t r = GOALS_R;
    kit_panel(fb, r);
    goals_tabs(fb, r);
    if (goal_tab == TAB_GOALS) draw_goal_list(fb, r);
    else plan_tab_draw(fb, r);
    kit_text_c(fb, r, r.y + r.h - 22, HINT("A: CHOOSE   B: BACK", "SPACE: CHOOSE  ESC: BACK"), K_MUTED);
}

void goals_update(const input_t *in, int dy)
{
    if (goal_tab == TAB_GOALS) {
        scroll += dy;
        if (scroll > NGOAL - GOAL_ROWS) scroll = NGOAL - GOAL_ROWS;
        if (scroll < 0) scroll = 0;
        if (in->pressed & (BTN_A | BTN_B | BTN_START)) menu_pop();
        return;
    }
    if (plan_tab_update(in, dy)) { menu_open(SC_PLAY, 0); return; }
    if (!dy && (in->pressed & (BTN_B | BTN_START))) { sfx(SFX_BACK); menu_pop(); }
}
