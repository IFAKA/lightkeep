/*
 * kit.h - THE component library. Every screen (menus, places, photos, the
 * collection...) is built from the parts declared here, and from nothing else:
 * no colour, no pixel, no font size appears outside kit.c and ui.c.
 *
 * The rule (see UI.md): need a part that is not here? Add it here first, as a
 * function that takes a rectangle and what to show, then use it. Need a
 * different look? Change the part, not the screen. The block at the end makes
 * the compiler refuse a screen that reaches under the library.
 */
#ifndef KIT_H
#define KIT_H

#include "lightkeep.h"

/* Colours are roles, never RGB. */
typedef enum {
    K_TEXT,        /* what to read */
    K_MUTED,       /* hints, what is not selected */
    K_TITLE,       /* headings, the one thing to look at */
    K_GOOD,        /* done, can be made, found */
    K_BAD,         /* not enough, wrong, cannot be undone */
    K_INFO,        /* a suggestion, a name to take */
    K_DIM,         /* an action that does nothing here */
    K_GHOST,       /* letters suggested, not typed */
    K_SHOUT        /* the game's name */
} tone_t;

typedef enum { KT_IDLE, KT_ON, KT_READY, KT_COLD } tile_t;      /* a cell: resting, under the cursor, can be made, cannot */
typedef enum { KI_NORMAL, KI_DIM, KI_SHADOW } look_t;           /* an item icon: as is, half bright, an outline (not found) */

/* text: the one reading size, KIT_BODY (scale 2: 10 px letters); a scale below it is raised to it.
   KIT_LINE is one body line with its gap. */
#define KIT_BODY 2
#define KIT_LINE 13
void kit_text(uint16_t *fb, int x, int y, const char *s, tone_t t);
void kit_text_sc(uint16_t *fb, int x, int y, const char *s, tone_t t, int scale);
void kit_text_c(uint16_t *fb, rect_t r, int y, const char *s, tone_t t);                      /* centred in r */
void kit_text_cs(uint16_t *fb, int x, int w, int y, const char *s, tone_t t, int scale);      /* centred in x .. x + w */
void kit_text_r(uint16_t *fb, int right, int y, const char *s, tone_t t);                     /* ending at right */
void kit_text_rs(uint16_t *fb, int right, int y, const char *s, tone_t t, int scale);        /* ending at right, at a scale */
int  kit_width(const char *s);                                                                /* of kit_text */
int  kit_paragraph(uint16_t *fb, int x, int y, int w, const char *s, tone_t t);               /* wrapped; lines (fb 0: only count) */
void kit_text_clip(uint16_t *fb, int x, int y, int w, const char *s, tone_t t);              /* one line, cut with .. where it would pass w */

/* Flowing text: any amount of text in a rectangle, wrapped to its width and scrolled, nothing stored (the
   struct lives on the screen's stack). A screen draws twice from the same function: once with fb 0 to
   measure (kit_flow_fit gives the top row that keeps the highlighted block in view), once to draw. */
typedef struct { uint16_t *fb; rect_t r; int top, row, a, b; bool hi; } kit_flow_t;
void kit_flow_begin(kit_flow_t *f, uint16_t *fb, rect_t r, int top);   /* fb 0: only measure */
void kit_flow(kit_flow_t *f, tone_t t, const char *s);                 /* wrapped, from the left */
void kit_flow_c(kit_flow_t *f, tone_t t, const char *s);               /* wrapped, each line centred */
void kit_flow_gap(kit_flow_t *f, int rows);                            /* blank rows */
void kit_flow_hi(kit_flow_t *f, bool on);                              /* the rows that follow sit under the cursor */
int  kit_flow_fit(const kit_flow_t *f, int top);                       /* top kept in range, and the highlighted block in view */
int  kit_flow_end(kit_flow_t *f);                                      /* scroll bar and arrows if it does not fit; rows in all */

/* containers */
void kit_panel(uint16_t *fb, rect_t r);                         /* a screen's window */
void kit_tile(uint16_t *fb, rect_t r, tile_t state);            /* a framed cell, card or field */
void kit_row(uint16_t *fb, int x, int y, int w, int h);         /* the row under the cursor */
void kit_blank(uint16_t *fb, int x, int y, int w, int h);       /* a picture not there yet */
typedef void (*kit_rows_fn)(int row, uint16_t *out);                 /* row `row` of a w x h picture, w pixels */
void kit_picture(uint16_t *fb, rect_t r, int w, int h, kit_rows_fn rows);   /* a small picture (w <= 64) stretched smooth over r, inside the clip */
void kit_stage(uint16_t *fb, rect_t r);                         /* where a character is shown */
void kit_bar(uint16_t *fb, rect_t r);                           /* a strip of text over the view */
void kit_progress(uint16_t *fb, rect_t r, int pct);             /* a work bar: r's track filled pct of 100 (two rects) */
void kit_meter(uint16_t *fb, rect_t r, int pct, tone_t t);      /* a small gauge in a tone, on a dark edge (a HUD level: oil, dawn, load) */
void kit_flash(uint16_t *fb, rect_t r);                         /* the camera's flash */
void kit_letterbox(uint16_t *fb);                               /* around a view smaller than the screen */
void kit_landscape(uint16_t *fb, rect_t r, uint32_t seed, bool empty);   /* a world's card picture, from its seed */
void kit_badge(uint16_t *fb, rect_t r, const char *s, tone_t t, int scale);   /* text on a dark label, bottom right of r */

/* headers, footers, scrolling */
void kit_title(uint16_t *fb, rect_t r, const char *title, const char *status, tone_t status_tone);   /* title left, status right if it fits */
void kit_tabs(uint16_t *fb, rect_t r, const char *const *labels, int n, int on);   /* a screen's tabs along its top; the one on is underlined */
void kit_footer(uint16_t *fb, rect_t r, int y, const char *act, bool act_ok, const char *go);        /* what buttons do; how to go on / out */
void kit_scrollbar(uint16_t *fb, int x, int y, int h, int top, int vis, int total);
void kit_more(uint16_t *fb, int x, int y, bool up, tone_t t);   /* there is more up / down */

/* things */
void kit_item(uint16_t *fb, int x, int y, int id, look_t look); /* 16 x 16 */
void kit_slot(uint16_t *fb, int x, int y, const slot_t *s, bool hi);   /* 22 x 22: icon, count, wear */
void kit_slot_pop(uint16_t *fb, int x, int y, const slot_t *s, bool hi, int lift);   /* its contents lift up out of it */
void kit_count(uint16_t *fb, int x, int y, int n);              /* a count in a 22 x 22 cell's corner */
int  kit_chip(uint16_t *fb, int x, int y, int id, const char *s, tone_t t);   /* icon + text; width (fb 0: only that) */
void kit_pixmap(uint16_t *fb, int x, int y, const char *const rows[8]);       /* 8 x 8 art at 2 px: letters name colours */
void kit_pixmap16(uint16_t *fb, int x, int y, const char *const rows[16], look_t look);   /* 16 x 16 art at 1 px; KI_SHADOW: its dark outline (not found) */
void kit_compass(uint16_t *fb, int x, int y, int way, tone_t t);              /* an arrow in 18 x 18; way 0..15 clockwise from up */
rect_t kit_pin(uint16_t *fb, int cx, int cy, const char *const art[8], const char *label, int edge);   /* a marker in the world centred on cx, cy: art on a plate, a label, chevrons on the edges (MK_L|R|U|D bits); returns what it covers (fb 0: only that) */
void kit_label(uint16_t *fb, int x, int y, int w, int h);       /* the dark plate of a HUD chip, with its gold line */
void kit_logo(uint16_t *fb, int x, int w, int y, const char *s);   /* the game's name in block letters, centred in x .. x + w */

/* for tests: the colour a role is drawn in, and the logo's three */
uint16_t kit_tone_rgb(tone_t t);
void     kit_logo_tones(uint16_t t[3]);

#ifndef KIT_IMPL
/* Screens go through the parts above. These are the layers below. */
#pragma GCC poison ui_fill ui_text ui_text_3d ui_text_w ui_arrow ui_item ui_item_shadow ui_item_dim ui_slot ui_wrap
#ifdef KIT_SCREEN
#undef RGB565
#pragma GCC poison RGB565
#endif
#endif

#endif /* KIT_H */
