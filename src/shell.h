/* shell.h - a photo's visible shell (shell.c): the cells, columns and edits its picture reads, recorded when it is taken and put back to show it. */
#ifndef SHELL_H
#define SHELL_H
#define SHELL_CAP 3072                     /* bytes a shell may take (header included); more: the photo keeps its medium picture */
#define SHELL_VER 1
typedef struct {
    uint8_t  ver, flags;
    int16_t  ox, oz;                       /* the window it was taken in */
    uint8_t  rox, roz, top, wx_on, wx_snow, fog, cave, tense, wetn, snown, asalt, pad;   /* fog, cave, tense: the air it was taken in (what the drawing reads of the player's own place) */
    uint16_t acut, wx_t, ncells, ncols, nedits, nbytes, wdummy;   /* wdummy: a column nothing reads that holds the "some water flows" bit */
} shell_hd_t;
extern void (*sh_rd)(int kind, int a, int b, int c);   /* render_rec.c */

void   shell_rec_begin(void);                   /* empty tables */
void   shell_rec_hook(bool on);                 /* the drawing's reads are noted while on */
int    shell_rec_cells(void);                  /* cells recorded (tests) */
bool   shell_rec_ok(void);                      /* nothing was over a limit */
size_t shell_pack(uint8_t *out, size_t cap, int wx_on, int wx_snow, int wx_t);   /* the bytes (0: too big, or a limit passed) */
typedef struct { uint8_t *p; uint32_t cap, n, acc; uint8_t nb; bool bad; } bw_t;
typedef struct { bw_t w; int16_t c, last, ncols; uint8_t phase; bool any_w : 1, w_read : 1; } shell_pk_t;   /* (the pack's state between steps) */
void   shell_pack_begin(uint8_t *out, size_t cap, int wx_on, int wx_snow, int wx_t, shell_pk_t *pkp);   /* the same in steps: begin, then step until it is not SIZE_MAX */
size_t shell_pack_step(int work, shell_pk_t *pkp);             /* about that many probes of the cell table; the bytes when done, 0 failed, SIZE_MAX more to do */
/* The shell put into the window (every other cell is air) and its edits over the table; hd is the header. False: not a shell, or the edits
 * do not fit (the window is then unchanged only if nothing was done yet: the caller makes the world again). */
bool   shell_open(const uint8_t *blob, size_t n, uint16_t *ebsave, shell_hd_t *hd);
void   shell_close(const uint16_t *ebsave);     /* the live edits back (the window is made again by the caller) */
size_t shell_ram(void);
#endif
