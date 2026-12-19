/*
 * guide.h - what guide.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_GUIDE_H
#define LK_GUIDE_H

/* ---------- getting home (guide.c) ----------
 * Places: the start, a base for every bed slept in, marks the player saves
 * (with a photo when the world is saved), the graves. One marker in the world
 * sits on the one chosen and counts the blocks (pinned to the screen's edge,
 * toward it, when it is out of view); there it clears.
 * The way back: a trail of points 16 blocks apart (loops cut out) that the
 * marker follows back to where it began. Saved after the graves. */
enum { SP_BASE, SP_MARK, SP_START, SP_GRAVE, SP_TRAIL, SP_CUT5, SP_SPOT, SP_CUT7, SP_STAR, SP_GIFT, NSP };   /* (SP_SPOT: a bare spot, for tests; SP_CUT5 and SP_CUT7 were the photo and the plan: saved arrows keep their numbers, an old one of these two is switched off at load) */
const char *guide_look(int x, int y, int z);   /* what a spot looks like: "THE LAKE", "THE HOUSE", "MY SPOT" */
int  guide_bed(int x, int y, int z);       /* a bed slept in: its base (new if need be) is home; its number, 0 = no room */
void guide_bed_gone(int x, int y, int z);  /* a bed broken: its base goes */
bool guide_home(int *x, int *y, int *z);   /* the home bed, if any */
void guide_home_lost(void);                /* the home bed was not there: its base goes */
bool guide_to(int kind, int num, int x, int y, int z);   /* the arrow points there; false: already there */
void guide_off(void);                      /* no arrow */
void guide_next(void);                     /* D-pad down: the arrow to the next thing (plan, star, present, a mark, home, start), or off */
const char *way_word(int x, int z);        /* which way it is from where the player faces: "AHEAD, LEFT" ("" = right here) */
void guide_respawned(void);                /* a new trail starts here */
void guide_clear(void);                    /* a new world: only the start */
void guide_tick(void);                     /* a few times a second while playing */
void guide_hud(uint16_t *fb);              /* the marker (on the target, or pinned to the screen's edge toward it) */
uint32_t guide_sig(void);
rect_t guide_rect(void);                   /* what the marker covers now (empty: none) */
bool guide_marker(marker_t *m, int *d);    /* where it is and the blocks to go (tests); false: none */
bool guide_save(void);                     /* inside save_world's open file */
void guide_load(bool there);               /* inside load_world's; older saves: false */
size_t guide_size(void);
void places_open(void);                    /* the PLACES screen (pause menu) */
void places_update(const input_t *in, int dx, int dy);
void places_render(uint16_t *fb);
rect_t places_rect(void);
uint32_t places_sig(void);
int  places_count(int kind);               /* bases or marks kept */
void places_name(int kind, int num, char *b, int n);   /* as listed: BASE 2, CAVE, CAVE 2 (marks by num) */
void guide_mark_named(const char *nm8);    /* the letter entry's name for the pending mark (8, space padded) */
bool guide_on(int *kind, int *x, int *z);  /* what the arrow points to */
int  guide_trail(void);                    /* points on the way back */
bool guide_way_back(void);                 /* far enough out: PLACES lists BACK THE WAY I CAME */
size_t guide_ram(void);

#endif /* LK_GUIDE_H */
