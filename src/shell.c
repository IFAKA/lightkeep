/* shell.c - a photo's visible shell: only the cells, columns and edits its picture reads, kept in place of the 48 x 48 x 64 window.
 *
 * The drawing is built twice from one source (render_rec.c); the copy with the read hooks on (world.h SH_RD) is run once when a photo is taken
 * and tells sh_rd every cell (with something in it: a block, or a torch's light in air), column value (height, sky-light heights, look,
 * wetness, flowing-water bit) and edit it reads. The tables for that live in the light flood's scratch (nothing floods while the camera is
 * up). The shell is packed into a few bits a cell (gamma-coded gaps; the 8-bit values are read from the window as they are written), and put
 * back by scattering it into a window that is otherwise air: the drawing then reads the same cells, so the same picture. The sun map is
 * only a speed-up (the picture is the same without it), so a shell photo is drawn without it. DESIGN.md, Photos; HISTORY.md, milestone 17.
 */
#include "lightkeep.h"

#define NCOLS (WIN * WIN)
#define CELLS (WIN * WIN * WH)
#define HSLOTS 2048                        /* the cell hash: 3 bytes a slot (a cell's index is 18 bits) */
#define HMAX   1536                        /* cells it holds */
#define EMAX   EDIT_SPARE                  /* edits (the room world.c keeps for a shown photo's) */
#define PL     ((NCOLS + 7) / 8)           /* a plane of column bits */
#if LK_FAR
#define FAR_BYTES (((FAR_C * FAR_C + 7) / 8))
#else
#define FAR_BYTES 0
#endif
enum { P_CELL, P_COLH, P_COLHD, P_LOOK, P_WET, P_WCOL, NPLANE };

static uint8_t *hq, *hv;                   /* the scratch: the hash, the planes then the edits */
static sedit_t *he;
#if LK_FAR
#define FARB ((FAR_C * FAR_C + 7) / 8)
static uint8_t *hf;                        /* the far grid's slots read (bits), after the edits in the scratch */
static int fcx0, fcz0, ftop;               /* the ring's corner and top, as the drawing saw them */
static bool fseen;
#endif
static uint16_t n_cells, n_edits;
static bool in_hook;
int shell_cut;                                             /* items the limits left out of the shells recorded since the last begin (tests; 0 for any ordinary picture) */

static inline unsigned slot_of(uint32_t a) { return (a * 2654435761u) >> 21; }
static inline uint32_t hget(unsigned s) { return hq[3 * s] | hq[3 * s + 1] << 8 | (uint32_t)hq[3 * s + 2] << 16; }

static uint32_t recent[16];                /* the cells last read, by low bits: a draw reads one cell several times in a row, and most of the time is these repeats */

static void h_add(uint32_t a)
{
    if (recent[a & 15] == a + 1) return;
    recent[a & 15] = a + 1;
    unsigned s = slot_of(a);
    for (;; s = (s + 1) & (HSLOTS - 1)) {
        uint32_t v = hget(s);
        if (v == a) return;
        if (v == 0xFFFFFFu) break;
    }
    if (n_cells == HMAX) { shell_cut++; return; }     /* (a picture that reads more than a shell holds loses the rest: air, and the cut is counted) */
    hq[3 * s] = (uint8_t)a; hq[3 * s + 1] = (uint8_t)(a >> 8); hq[3 * s + 2] = (uint8_t)(a >> 16);
    n_cells++;
    hv[P_CELL * PL + (a / WH >> 3)] |= (uint8_t)(1 << (a / WH & 7));
}

static bool h_has(uint32_t a)
{
    for (unsigned s = slot_of(a);; s = (s + 1) & (HSLOTS - 1)) {
        uint32_t v = hget(s);
        if (v == a) return true;
        if (v == 0xFFFFFFu) return false;
    }
}

static inline bool plane_get(int p, int c) { return hv[p * PL + (c >> 3)] >> (c & 7) & 1; }

static void rec_hook(int kind, int a, int b, int c)
{
    switch (kind) {
    case SHK_VOX: if ((unsigned)a < CELLS && vox[a]) h_add((uint32_t)a); break;
    case SHK_COLH: case SHK_COLHD: case SHK_LOOK: case SHK_WET: hv[kind * PL + (a >> 3)] |= (uint8_t)(1 << (a & 7)); break;
    case SHK_WCOL: hv[P_WCOL * PL + (a >> 3)] |= (uint8_t)(1 << (a & 7)); break;
    case SHK_EDIT: {
        if (in_hook || !in_window(a, c) || (unsigned)b >= WH) break;
        int x = a - ox, z = c - oz;
        for (int i = 0; i < n_edits; i++) if (he[i].x == x && he[i].z == z && he[i].y == b) return;
        in_hook = true;                                    /* (a hooked world.c asks of the edit itself) */
        const edit_t *e = edit_find(a, b, c);
        in_hook = false;
        if (!e) break;
        if (n_edits == EMAX) { shell_cut++; break; }
        he[n_edits++] = (sedit_t){(uint8_t)x, (uint8_t)z, (uint8_t)b, e->b};
        break;
    }
#if LK_FAR
    case SHK_FAR: hf[a >> 3] |= (uint8_t)(1 << (a & 7)); break;
    case SHK_FARB: fseen = true; fcx0 = a; fcz0 = b; ftop = c; break;
#endif
    default: break;                                        /* (SHK_CTOP: the sun map is not drawn from a shell) */
    }
}

void shell_rec_begin(void)
{
    size_t qn, vn;
    world_scratch(&hq, &qn, &hv, &vn);                     /* (the scratch is the light flood's, sized for this: _Static_assert in world.c) */
    memset(hq, 0xFF, HSLOTS * 3);
    memset(hv, 0, NPLANE * PL);
    he = (sedit_t *)(hv + NPLANE * PL);
#if LK_FAR
    hf = (uint8_t *)(he + EMAX); memset(hf, 0, FARB); fseen = false;
#endif
    n_cells = n_edits = 0; shell_cut = 0; in_hook = false; memset(recent, 0, sizeof recent);
}

void shell_rec_hook(bool on) { sh_rd = on ? rec_hook : NULL; }
int shell_rec_cells(void) { return n_cells; }

/* ---------- bits ---------- */

static void bw_put(bw_t *w, uint32_t v, int n)             /* n <= 24 */
{
    if (!n) return;
    w->acc = (w->acc << n) | (v & ((1u << n) - 1));
    w->nb += n;
    while (w->nb >= 8) {
        w->nb -= 8;
        if (w->n < w->cap) w->p[w->n] = (uint8_t)(w->acc >> w->nb); else w->bad = true;
        w->n++;
    }
    w->acc &= (1u << w->nb) - 1;
}
static void bw_gamma(bw_t *w, uint32_t n)                  /* Elias gamma of n >= 0 */
{
    uint32_t v = n + 1;
    int l = 31 - __builtin_clz(v);
    bw_put(w, 0, l);
    bw_put(w, v, l + 1);
}
static void bw_zig(bw_t *w, int v) { bw_gamma(w, v < 0 ? (uint32_t)(-2 * v - 1) : (uint32_t)(2 * v)); }
static void bw_end(bw_t *w) { if (w->nb) bw_put(w, 0, 8 - w->nb); }

typedef struct { const uint8_t *p; size_t n, at; uint32_t acc; int nb; bool bad; } br_t;
static uint32_t br_get(br_t *r, int n)
{
    while (r->nb < n) {
        uint32_t b = 0;
        if (r->at < r->n) b = r->p[r->at]; else r->bad = true;
        r->at++;
        r->acc = (r->acc << 8) | b;
        r->nb += 8;
    }
    r->nb -= n;
    uint32_t v = (r->acc >> r->nb) & ((1u << n) - 1);
    r->acc &= (1u << r->nb) - 1;
    return v;
}
static uint32_t br_gamma(br_t *r)
{
    int l = 0;
    while (!br_get(r, 1)) { if (++l > 20 || r->bad) { r->bad = true; return 0; } }
    return ((1u << l) | br_get(r, l)) - 1;
}
static int br_zig(br_t *r) { uint32_t v = br_gamma(r); return v & 1 ? -(int)((v + 1) >> 1) : (int)(v >> 1); }

/* ---------- pack ---------- */

static int col_flags(int c)
{
    int f = 0;
    for (int p = P_COLH; p <= P_WCOL; p++) f |= plane_get(p, c) << (p - P_COLH);
    return f;
}

/* The pack in steps (a step is a few thousand probes of the cell table: the whole at once was 3 M instructions, 58 ms on the board): the state
   between steps is the bit writer, the header, the phase and the column it is at. */
#define pk (*pkp)                                          /* (the state is the caller's: the recorder keeps it in the picture scratch, free by then) */
#define PH ((shell_hd_t *)(pk.w.p - sizeof(shell_hd_t)))   /* (the header is written in place, in front of the bytes) */

void shell_pack_begin(uint8_t *out, size_t cap, int wx_on, int wx_snow, int wx_t, shell_pk_t *pkp)
{
    memset(&pk, 0, sizeof pk);
    pk.w = (bw_t){out + sizeof(shell_hd_t), (uint32_t)(cap - sizeof(shell_hd_t)), 0, 0, 0, false};
    shell_hd_t *h = PH;
    memset(h, 0, sizeof *h);
    h->ver = SHELL_VER;
    h->ox = (int16_t)ox; h->oz = (int16_t)oz; h->rox = (uint8_t)rox; h->roz = (uint8_t)roz; h->top = (uint8_t)top;
    h->wx_on = (uint8_t)wx_on; h->wx_snow = (uint8_t)wx_snow; h->wx_t = (uint16_t)wx_t;
    h->nedits = n_edits; h->wdummy = 0xFFFF;
    pk.last = -1;
}

/* What each part may take of the shell's bytes, so that whatever a picture read, the whole fits SHELL_CAP and no part starves the later ones:
 * a part stops (the rest is left out and counted in shell_cut) when its worst next item would pass its limit, and the limit of an earlier part
 * leaves the later parts' reserve free. The edits' reserve is their worst case (EMAX x 26 bits), so they are never cut by the byte limit. */
#define PAY      (SHELL_CAP - (int)sizeof(shell_hd_t))      /* bytes of bits */
#define R_EDITS  ((EMAX * 26 + 7) / 8)
#define R_FAR    300
#define R_COLS   500
#define L_CELLS  (PAY - R_COLS - R_EDITS - R_FAR)
#define L_COLS   (PAY - R_EDITS - R_FAR)
#define L_FAR    PAY
#define COL_BITS (23 + 5 + 7 + 17 * SKY_R + 4 + 2 + 1)    /* a column's worst: gap gamma (2304), flags, height, sky heights, look, wet, water */
_Static_assert(EMAX * 26 <= R_EDITS * 8 && L_CELLS > 0, "the reserves fit the shell");
static inline int used_bits(const bw_t *w) { return (int)w->n * 8 + w->nb; }

static int gamma_bits(uint32_t n) { return 2 * (31 - __builtin_clz(n + 1)) + 1; }

/* Up to `work` probes more. Returns the bytes when done (always: nothing here can fail), SIZE_MAX when it goes on. */
size_t shell_pack_step(int work, shell_pk_t *pkp)
{
    bw_t *w = &pk.w;
    if (pk.phase == 0) {                                   /* the cells, column by column */
        for (; pk.c < NCOLS; pk.c++) {
            if (work <= 0) return SIZE_MAX;
            work--;
            int c = pk.c;
            if (!plane_get(P_CELL, c)) continue;
            work -= WH;
            uint8_t ys[WH];
            int n = 0;
            for (int y = 0; y < WH; y++) if (h_has((uint32_t)(c * WH + y))) ys[n++] = (uint8_t)y;
            int room = L_CELLS * 8 - used_bits(w) - 23 - 11;       /* what is left after the column's own header */
            int k = 0;
            for (int i = 0, bits = 0; i < n; i++) {
                bits += gamma_bits((uint32_t)(ys[i] - (i ? ys[i - 1] + 1 : 0))) + 8;
                if (bits > room) break;
                k = i + 1;
            }
            if (k < n) { shell_cut += n - k; pk.cut = true; }
            if (k) {
                bw_gamma(w, (uint32_t)(c - pk.last - 1)); pk.last = c;
                bw_gamma(w, (uint32_t)(k - 1));
                for (int i = 0; i < k; i++) {
                    bw_gamma(w, (uint32_t)(ys[i] - (i ? ys[i - 1] + 1 : 0)));
                    bw_put(w, vox[c * WH + ys[i]], 8);
                }
                pk.ncells += (uint16_t)k;
            }
            if (pk.cut) { for (c++; c < NCOLS; c++) if (plane_get(P_CELL, c)) { for (int y = 0; y < WH; y++) shell_cut += h_has((uint32_t)(c * WH + y)); } pk.c = NCOLS; break; }
        }
        for (size_t i = 0; i < sizeof wcol; i++) pk.any_w |= wcol[i] != 0;
        pk.phase = 1; pk.c = 0; pk.last = -1;
    }
    if (pk.phase == 1) {                                   /* the columns (at most NCOLS - HMAX - 1 of them, so a column nothing reads is left: see wdummy) */
        for (; pk.c < NCOLS; pk.c++) {
            if (work <= 0) return SIZE_MAX;
            work -= 2;
            int c = pk.c, f = col_flags(c);
            if (!f) continue;
            if (used_bits(w) + COL_BITS > L_COLS * 8 || pk.ncols >= NCOLS - HMAX - 1) { shell_cut++; pk.stop = true; continue; }
            pk.ncols++;
            bw_gamma(w, (uint32_t)(c - pk.last - 1)); pk.last = c;
            bw_put(w, (uint32_t)f, 5);
            if (f & 3) bw_put(w, colh[c], 7);
            if (f & 2) { int prev = colh[c]; for (int r = 0; r < SKY_R; r++) { bw_zig(w, prev - colhd[c][r]); prev = colhd[c][r]; } }
            if (f & 4) bw_put(w, (uint32_t)(clook[c >> 1] >> ((c & 1) << 2) & 15), 4);
            if (f & 8) bw_put(w, (uint32_t)(cwet[c >> 2] >> ((c & 3) << 1) & 3), 2);
            if (f & 16) { int b = wcol[c >> 3] >> (c & 7) & 1; bw_put(w, (uint32_t)b, 1); pk.w_read |= b; }
        }
        if (pk.any_w && !pk.w_read) {                      /* "some column holds flowing water" is read as a whole: a column nothing reads has the bit. One exists: at most HMAX columns hold cells and NCOLS - HMAX - 1 were written */
            for (int c = NCOLS - 1; c >= 0; c--) if (!plane_get(P_CELL, c) && (!col_flags(c) || pk.stop || c > pk.last)) { PH->wdummy = (uint16_t)c; break; }
        }
        pk.phase = 2;
        return SIZE_MAX;
    }
    for (int i = 0; i < n_edits; i++) {
        bw_put(w, he[i].x, 6); bw_put(w, he[i].z, 6); bw_put(w, he[i].y, 6); bw_put(w, he[i].b, 8);
    }
#if LK_FAR
    if (fseen) {                                           /* the far ground the rays that left the window walked: the ring's corner and top, then each cell it read */
        int room = L_FAR * 8 - used_bits(w) - 2 * 12 - 7 - 21;      /* (the corner's two numbers, the top, the count) */
        int nf = 0, bits = 0, lastf = -1;
        for (int i = 0; i < FAR_C * FAR_C; i++) {
            if (!(hf[i >> 3] >> (i & 7) & 1)) continue;
            bits += gamma_bits((uint32_t)(i - lastf - 1)) + 8; lastf = i;
            if (bits > room) { shell_cut++; continue; }
            nf++;
        }
        if (room > 0) {
            PH->flags |= 1;
            bw_zig(w, fcx0); bw_zig(w, fcz0); bw_put(w, (uint32_t)ftop, 7);
            bw_gamma(w, (uint32_t)nf);
            lastf = -1;
            for (int i = 0, k = 0; i < FAR_C * FAR_C && k < nf; i++) {
                if (!(hf[i >> 3] >> (i & 7) & 1)) continue;
                bw_gamma(w, (uint32_t)(i - lastf - 1)); lastf = i; k++;
                bw_put(w, far_g[i], 8);
            }
        }
    }
#endif
    bw_end(w);
    pk.phase = 9;
    PH->ncells = pk.ncells; PH->ncols = (uint16_t)pk.ncols; PH->nbytes = (uint16_t)w->n;
    return sizeof(shell_hd_t) + w->n;
}

size_t shell_pack(uint8_t *out, size_t cap, int wx_on, int wx_snow, int wx_t)
{
    shell_pk_t st;
    shell_pack_begin(out, cap, wx_on, wx_snow, wx_t, &st);
    size_t n;
    while ((n = shell_pack_step(1 << 30, &st)) == SIZE_MAX) {}
    return n;
}

/* ---------- open ---------- */

bool shell_open(const uint8_t *blob, size_t n, uint16_t *ebsave, shell_hd_t *hd)
{
    shell_hd_t h;
    if (n < sizeof h) return false;
    memcpy(&h, blob, sizeof h);
    if (h.ver != SHELL_VER || n < sizeof h + h.nbytes || h.nedits > EMAX || h.rox >= WIN || h.roz >= WIN) return false;
    br_t r = {blob + sizeof h, h.nbytes, 0, 0, 0, false};
    /* the edits come last in the stream: read the cells and columns to find them, after the window is cleared (a bad stream leaves a window
       of air, which the caller makes again) */
    ox = h.ox; oz = h.oz; rox = h.rox; roz = h.roz; top = h.top;
    memset(vox, 0, sizeof vox); memset(colh, 0, sizeof colh); memset(colhd, 0, sizeof colhd);
    memset(clook, 0, WIN * WIN / 2); memset(cwet, 0, WIN * WIN / 4); memset(wcol, 0, sizeof wcol);
    int last = -1;
    for (int k = 0; k < h.ncells;) {
        int c = last + 1 + (int)br_gamma(&r), cnt = (int)br_gamma(&r) + 1, y = 0;
        last = c;
        if (c >= NCOLS || r.bad) return false;
        for (int i = 0; i < cnt; i++, k++) {
            y += (int)br_gamma(&r);
            if (y >= WH || r.bad) return false;
            vox[c * WH + y] = (uint8_t)br_get(&r, 8);
            y++;
        }
    }
    last = -1;
    for (int k = 0; k < h.ncols; k++) {
        int c = last + 1 + (int)br_gamma(&r), f = (int)br_get(&r, 5);
        last = c;
        if (c >= NCOLS || r.bad) return false;
        if (f & 3) colh[c] = (uint8_t)br_get(&r, 7);
        if (f & 2) { int prev = colh[c]; for (int q = 0; q < SKY_R; q++) { prev -= br_zig(&r); colhd[c][q] = (uint8_t)prev; } }
        if (f & 4) clook[c >> 1] = (uint8_t)(clook[c >> 1] | br_get(&r, 4) << ((c & 1) << 2));
        if (f & 8) cwet[c >> 2] = (uint8_t)(cwet[c >> 2] | br_get(&r, 2) << ((c & 3) << 1));
        if (f & 16) { if (br_get(&r, 1)) wcol[c >> 3] |= (uint8_t)(1 << (c & 7)); }
    }
    if (h.wdummy < NCOLS) wcol[h.wdummy >> 3] |= (uint8_t)(1 << (h.wdummy & 7));
    sedit_t el[EMAX];
    for (int i = 0; i < h.nedits; i++) {
        el[i].x = (uint8_t)br_get(&r, 6); el[i].z = (uint8_t)br_get(&r, 6); el[i].y = (uint8_t)br_get(&r, 6); el[i].b = (uint8_t)br_get(&r, 8);
    }
#if LK_FAR
    if (h.flags & 1) {                                     /* the far ground: an empty grid with only the cells the picture read */
        int cx0 = br_zig(&r), cz0 = br_zig(&r), ft = (int)br_get(&r, 7), nf = (int)br_gamma(&r), lf = -1;
        if (r.bad || nf > FAR_C * FAR_C) return false;
        far_shell(cx0, cz0, ft);
        for (int i = 0; i < nf; i++) {
            lf += 1 + (int)br_gamma(&r);
            if (lf >= FAR_C * FAR_C || r.bad) return false;
            far_g[lf] = (uint8_t)br_get(&r, 8);
        }
    } else far_shell(0, 0, 0);
#endif
    if (r.bad) return false;
    edits_overlay(el, h.nedits, ebsave);
    world_ver += 7; ctop_ver++; memset(ctop_bits, 0xFF, sizeof ctop_bits); ctop_any = true;   /* (every column may be new) */
    *hd = h;
    return true;
}

void shell_close(const uint16_t *ebsave)
{
    edits_overlay_end(ebsave);
#if LK_FAR
    far_reset();                                           /* (the live far ground is made again by the update) */
#endif
}

size_t shell_ram(void) { return sizeof recent + sizeof hq + sizeof hv + sizeof he + sizeof n_cells + sizeof n_edits + 2
#if LK_FAR
         + sizeof hf + sizeof fcx0 + sizeof fcz0 + sizeof ftop + sizeof fseen
#endif
         ; }
