/*
 * save.h - what save.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_SAVE_H
#define LK_SAVE_H

/* ---------- saves (save.c) ---------- */
bool save_world(int slot);
void save_erase(int slot);                 /* a world deleted: its slot and its edit logs */
void save_forget(void);                    /* a new world in RAM: no log yet */
bool load_world(int slot);
bool slot_info(int slot, meta_t *m);
void settings_load(void);
void settings_save(void);

#endif /* LK_SAVE_H */
