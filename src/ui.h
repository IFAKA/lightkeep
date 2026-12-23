/*
 * ui.h - what ui.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_UI_H
#define LK_UI_H

/* ---------- interface (ui.c) ---------- */
void ui_init(void);
void ui_set_clip(rect_t r);
rect_t ui_get_clip(void);
bool ui_visible(int x, int y, int w, int h);              /* inside the clip at all? */
void ui_fill(uint16_t *fb, int x, int y, int w, int h, uint16_t c);
void ui_text(uint16_t *fb, int x, int y, const char *s, uint16_t c, int sc);
void ui_text_3d(uint16_t *fb, int x, int y, const char *s, int sc, uint16_t top, uint16_t face, uint16_t side);   /* block letters */
int  ui_text_w(const char *s, int sc);
void ui_arrow(uint16_t *fb, int x, int y, bool up, uint16_t c);
int  ui_fmt(char *b, int n, const char *f, ...);          /* snprintf for %s %d %u %02u */
void ui_item(uint16_t *fb, int x, int y, int id);         /* 16x16 icon */
uint16_t item_color(int id);                              /* the colour of its icon, for bits of it in the air */
void ui_item_shadow(uint16_t *fb, int x, int y, int id);  /* its dark outline: not found yet */
void ui_item_dim(uint16_t *fb, int x, int y, int id);     /* at half brightness: can't be made yet */
int  ui_wrap(uint16_t *fb, int x, int y, int w, const char *s, uint16_t c);   /* lines drawn (fb 0: count) */
void ui_slot(uint16_t *fb, int x, int y, const slot_t *s, bool hi);
void ui_slot_lift(uint16_t *fb, int x, int y, const slot_t *s, bool hi, int lift);

void ui_overlays(uint16_t *fb);                           /* crosshair, HUD, toast */
void toast(const char *a, const char *b);
void toast_now(const char *a, const char *b);            /* skips the queue: feedback on a tap */
void toast_tick(void);
void toast_clear(void);

void toast_hold(bool on);                  /* true: toasts wait (a screen that must stand alone) */
uint32_t toast_sig(void);
int      charge_bar(void);                 /* the attack charge bar's width, 0: none */
int      toast_dy(void);                   /* the toast's offset while it drops in or leaves (motion) */
void     ui_dim(uint16_t *fb, rect_t r, int k);   /* a rectangle at brightness k / 32 */
int      menu_fade(void);                  /* a panel's entrance: its brightness this frame, 0..32 (32: settled) */
bool toast_peek(int k, char *a, char *b);                 /* the toast showing (0) or the k-th waiting (40 chars each) */
void slot_gained(int i);                                  /* inventory slot i got more: flash it on the hotbar, pop it */
#define POP_F 6
int slot_pop(int i);                                      /* how far slot i's contents stand up this frame (0: still) */
void hearts_hit(int from);                                /* about to lose hearts from this hp: they blink */
int hunger_bob(void);                                      /* 1 on the beats the food icons bob a pixel while hunger shows (food 3 or less; calm view motion: 0) */
uint32_t gain_sig(void);
void ui_pickup(int id, int n);            /* something went to the bag, out of sight: "+2 COAL" where the held thing's name shows */
uint32_t hand_sig(void);                   /* the hand's place and what it holds (the HUD redraws when it changes) */
size_t ui_ram(void);
#define HUD_TOP  (VY + LK_VIEW_H - 64)
#define HAND_BOX ((rect_t){VX + LK_VIEW_W - 170, VY + LK_VIEW_H - 128, 170, 128 - 64})   /* the hand above the HUD strip (eating brings it left and up) */
#define TOAST_H  40
#define LINE     18                        /* a text line in menus: 10 px letters + gap */

#endif /* LK_UI_H */
