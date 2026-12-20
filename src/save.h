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
#define FLASH_NEED 3                     /* erased sectors a store that can wait asks svc_flash_ready for: the object's piece, and the cache's dirty piece it pushes out first */
#define AUTO_NEED_SECTORS 3              /* a waiting autosave wants this many ready: a region's part, the slot's, and the cache's dirty piece */
void settings_save(void);
void settings_save_soon(void);   /* in play: when an erased sector is ready (settings_flush, every frame; at most 60 s); else now. A power-off or a quit uses settings_save */
void settings_flush(void);

#endif /* LK_SAVE_H */
