/*
 * menus.h - what menus*.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_MENUS_H
#define LK_MENUS_H

/* ---------- screens (menus.c) ---------- */
enum { SC_PLAY, SC_TITLE, SC_SLOTS, SC_MODE, SC_DELETE, SC_SETTINGS, SC_PAUSE, SC_INV, SC_GOALS,
       SC_DEAD, SC_END, SC_DAILY, SC_RACE, SC_ALBUM, SC_WARDROBE, SC_ENTRY, SC_PARENT, SC_REST,
       SC_CAMERA, SC_PHOTOS, SC_BYE, SC_PLACES, SC_GALLERY, SC_NAMES, SC_GIFT, SC_TRAVEL, SC_KEEP,
       SC_TOOLS, SC_NOTEBOOK, SC_ROOF, SC_CONTROLS, SC_SEEYA };   /* (the last four are HOTEL's: games/hotel/screens.c) */
enum { E_WORLD_CODE, E_PET_NAME, E_PIN_UNLOCK, E_PIN_NEW, E_CHECK, E_PIN_BONUS, E_MARK_NAME, E_WORLD_NAME, E_PLAN_NAME };
extern int scr;
void keep_spot(int x, int y, int z);       /* SC_KEEP: the beacon it founds */
extern bool ui_kbm;                        /* the keyboard / mouse was used last: hints name their keys */
#define HINT(pad, kb) (ui_kbm ? (kb) : (pad))
void menu_open(int s, int arg);            /* a new menu (forgets where it came from) */
void menu_push(int s, int arg);            /* a menu on top: B comes back */
void menu_pop(void);                       /* back to the screen below */
bool menu_shows_view(void);                /* camera and photos: the view is the screen */
void entry_open(int kind, int arg);        /* letter / digit entry (codes, names, PIN) */
void names_open(int kind, int arg);        /* a pet's (E_PET_NAME, the pet) or the new world's name: ideas, then TYPE A NAME */
void menu_update(const input_t *in);
void menu_render(uint16_t *fb);            /* the opaque panel of the current screen (or of one closing) */
rect_t menu_panel(void);                   /* where that panel is this frame: a closing one folds to its middle */
void menu_tick(void);                      /* once a frame: the motion of panels closing and tabs */
void menu_backdrop(uint16_t *fb);          /* title text over the view (title screens) */
bool menu_in_game(void);                   /* the HUD shows under this screen */
rect_t menu_rect(void);
uint32_t menu_sig(void);
int menu_cursor(void);                     /* a list screen's chosen row (build/hotelkeys) */
const char *menu_info(int k);              /* a list screen's info line k, as last built (tests) */
size_t menus_ram(void);

#endif /* LK_MENUS_H */
