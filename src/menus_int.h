/*
 * menus.h - what the screens' files share: menus.c (the screen stack and most screens), menus_entry.c
 * (letter entry, name ideas), menus_inv.c (inventory), menus_goals.c (the PLAN screen's tabs).
 * Only those files include it; the rest of the game sees the screens through lightkeep.h.
 */
#ifndef MENUS_H
#define MENUS_H

/* the cursor and the screen's state (menus.c) */
extern int cur, scroll, area, gx, gy, station, del_slot;
extern int tab_t, tab_from, tab_dir;       /* a tab change's wipe */
extern slot_t hand, trashed;               /* the stack carried by the inventory cursor; the last thing trashed */
extern int hand_from;
extern int8_t st_cur[3];                   /* each station's last recipe */
extern int rename_slot;                    /* the world being renamed from CHOOSE A WORLD, else -1 */
extern char new_name[8];                   /* the name of the world being made, space padded */
extern int list[64], nlist;                /* recipes (or creative items) shown */
extern char race_msg[32];                  /* the answer of "check a friend's time" */
void close_menu(void);
int npets(void);
int ngifts(void);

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
#define INV_Y   4
#define INV_W   312
#define INV_H   232
void inv_update(const input_t *in, int dx, int dy);
void draw_inv(uint16_t *fb);

/* the PLAN screen's tabs (menus_goals.c) */
enum { TAB_PLAN, TAB_KEEPS, TAB_LIGHTS, TAB_NIGHTS, TAB_GOALS, NTAB };   /* (KEEPER: the goal list cut) */
#define NTAB_SHOWN 4
#define TAB_WIPE 3
#define GOALS_R ((rect_t){8, 8, 304, 224})
extern int goal_tab;                       /* the screen remembers its tab; PLAN once every goal is done */
extern int lt_n, lt_sel, lt_top, lt_nnear, kp_sel, nt_sel, kf_x, kf_y, kf_z, kf_sel, kf_state, kf_top;
extern uint8_t lt_rows[1 + 6 + NWK];
extern wonder_t lt_near[6];
void goals_update(const input_t *in, int dy);
void towns_focus(int slot);                  /* the TOWNS tab with that keep slot selected */
void draw_goals(uint16_t *fb);
void keep_found_update(const input_t *in, int dy);
void draw_keep_found(uint16_t *fb);

#endif
