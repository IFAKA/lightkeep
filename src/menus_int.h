/*
 * menus.h - what the screens' files share: menus.c (the screen stack and most screens), menus_entry.c
 * (letter entry, name ideas), menus_inv.c (inventory).
 * Only those files include it; the rest of the game sees the screens through lightkeep.h.
 */
#ifndef MENUS_H
#define MENUS_H

/* the cursor and the screen's state (menus.c) */
extern int cur, scroll, area, gx, gy, station, del_slot;
extern slot_t hand, trashed;               /* the stack carried by the inventory cursor; the last thing trashed */
extern int hand_from;
extern int8_t st_cur[3];                   /* each station's last recipe */
extern int rename_slot;                    /* the world being renamed from CHOOSE A WORLD, else -1 */
extern char new_name[8];                   /* the name of the world being made, space padded */
extern int list[64], nlist, nknown;
extern int ntab, tab_on;                    /* the recipe tabs shown (0: all fit in two rows) */
extern const char *tab_name[3];
void inv_tab(void);        /* recipes (or creative items) shown; from nknown on: the next tools */
extern char race_msg[32];                  /* the answer of "check a friend's time" */
void close_menu(void);
int npets(void);

/* letter entry (menus.c opens it, menus_entry.c runs it) */
typedef struct {
    int8_t kind, arg, len, pos;
    char buf[10], msg[32];                 /* names: 0 = an empty slot (the letters are always first) */
    char ghost[9];                         /* names: the word the letters so far complete to, "" = none */
    int8_t alt, nalt;                      /* which completion is shown, of how many */
} entry_t;
extern entry_t E;
typedef struct { int8_t kind, arg, sel, top, first, rolls; } names_t;
extern names_t NP;                         /* the name ideas (SC_NAMES) */
bool naming(void);
int typed_n(void);
char proposal(void);
void rename_open(int slot);             /* CHOOSE A WORLD: rename one */
void entry_refresh(void);
#define ENTRY_R ((rect_t){12, 36, 296, 168})
#define NP_R    ((rect_t){8, 8, 304, 224})
void entry_update(const input_t *in, int dx, int dy);
void draw_entry(uint16_t *fb);
void names_update(const input_t *in, int dy);
void draw_names(uint16_t *fb);

/* inventory (menus_inv.c) */
#define INV_X   4
#define INV_Y   22                 /* low: the panel hides the HUD's hotbar and leaves the sky open */
#define INV_W   312
#define INV_H   214
void inv_update(const input_t *in, int dx, int dy);
void draw_inv(uint16_t *fb);


#endif
