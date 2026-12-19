/*
 * save.h - what save.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_SAVE_H
#define LK_SAVE_H

/* ---------- saves (save.c) ---------- */
#define SAVE_CUT_BYTES (136 + 388 + 28 + 1136 + 280 + 50)   /* the cut towns, wonders, regions, raids and guards: zeros in a new save */
bool save_world(int slot);
int  save_world_step(int slot);            /* an autosave's share: one region of the unsaved changes, the slot with the last. 0 refused, 1 all saved, 2 more to come */
void save_erase(int slot);                 /* a world deleted: its slot and its edit logs */
void save_forget(void);                    /* a new world in RAM: no log yet */
bool load_world(int slot);
bool slot_info(int slot, meta_t *m);
void settings_load(void);
void settings_save(void);

#endif /* LK_SAVE_H */
