/*
 * render_int.h - what render.c and render_tex.c share (included only by them).
 */
#ifndef LK_RENDER_INT_H
#define LK_RENDER_INT_H

extern uint16_t tex_n[NBLOCK - 1], tex_end;  /* colours in each palette; the pool used up to tex_end */
extern uint8_t  crackm[8][8];              /* crack stage at which a texel cracks, 1..5 */
extern uint8_t  cutm[NBLOCK][8];           /* plants: bit u of row v set where the picture is solid */
void tex_init(void);                       /* render_tex.c: make every block's texture */

#endif /* LK_RENDER_INT_H */
