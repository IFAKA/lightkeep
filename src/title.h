/*
 * title.h - what title.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_TITLE_H
#define LK_TITLE_H

/* ---------- the picture behind the title menus (title.c) ---------- */
void title_begin(bool saved);              /* the title world is in (saved: the last one played): plan its shots */
void title_tick(void);                     /* every frame while the title is up */
bool title_eye(eye_t *e);                  /* the title's camera; false: not on the title */
void title_dim(uint16_t *fb, int y0, int y1);   /* the fade through black between shots */
size_t title_ram(void);

#endif /* LK_TITLE_H */
