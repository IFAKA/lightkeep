/*
 * kit.c - the component library: every screen is made of these (see kit.h and
 * UI.md). The only place besides ui.c that knows a colour or a pixel.
 */
#define KIT_IMPL
#include "kit.h"

#define C_TEXT   RGB565(255, 255, 255)
#define C_MUTED  RGB565(175, 175, 185)            /* 4.8:1 on SEL, 8:1 on PANEL */
#define C_TITLE  RGB565(255, 220, 110)
#define C_GOOD   RGB565(140, 230, 120)            /* good, bad, info and title are apart in value, not only in hue: */
#define C_BAD    RGB565(245, 100, 90)             /* under simulated deuteranopia (Machado 2009) their luminances are */
#define C_INFO   RGB565(120, 175, 255)            /* ~199, ~140, ~164 and ~223 of 255 (build/craft checks 20 apart) */
#define C_DIM    RGB565(110, 110, 125)
#define C_GHOST  RGB565(125, 130, 160)
#define C_SHOUT  RGB565(255, 235, 140)
#define C_PANEL  RGB565(26, 26, 38)
#define C_EDGE   RGB565(90, 90, 120)
#define C_SEL    RGB565(60, 60, 95)
#define C_DARK   RGB565(18, 18, 26)

static uint16_t tone(tone_t t)
{
    switch (t) {
    case K_MUTED: return C_MUTED;
    case K_TITLE: return C_TITLE;
    case K_GOOD:  return C_GOOD;
    case K_BAD:   return C_BAD;
    case K_INFO:  return C_INFO;
    case K_DIM:   return C_DIM;
    case K_GHOST: return C_GHOST;
    case K_SHOUT: return C_SHOUT;
    default:      return C_TEXT;
    }
}

uint16_t kit_tone_rgb(tone_t t) { return tone(t); }

/* ---------- text ---------- */

/* one body size: nothing reads below scale 2 (10 px letters on the 2.4" screen); the game name is the only bigger text */
static int body(int scale) { return scale < KIT_BODY ? KIT_BODY : scale; }

/* A PlayStation pad names its buttons otherwise: every "A:" the kit writes reads as that pad's name. */
static const char *pad_names(const char *s, char *out, size_t n)
{
    static const struct { char k; const char *name; } m[] = {{'A', "CROSS"}, {'B', "CIRCLE"}, {'X', "SQUARE"}, {'Y', "TRIANGLE"}, {'L', "L1"}, {'R', "R1"}};
    if (ui_kbm || !svc_pad_ps()) return s;
    size_t o = 0;
    for (const char *p = s; *p && o + 10 < n; p++) {
        const char *name = NULL;
        if (p[1] == ':' && (p == s || p[-1] == ' '))
            for (int i = 0; i < 6; i++) if (m[i].k == *p) name = m[i].name;
        if (name) while (*name) out[o++] = *name++;
        else out[o++] = *p;
    }
    out[o] = 0;
    return out;
}
static void names_text(uint16_t *fb, int x, int y, const char *s, uint16_t c, int sc) { char b[64]; ui_text(fb, x, y, pad_names(s, b, sizeof b), c, sc); }
static int names_w(const char *s, int sc) { char b[64]; return ui_text_w(pad_names(s, b, sizeof b), sc); }
#define ui_text names_text
#define ui_text_w names_w

void kit_text_sc(uint16_t *fb, int x, int y, const char *s, tone_t t, int scale) { ui_text(fb, x, y, s, tone(t), body(scale)); }
void kit_text(uint16_t *fb, int x, int y, const char *s, tone_t t) { ui_text(fb, x, y, s, tone(t), KIT_BODY); }
void kit_text_cs(uint16_t *fb, int x, int w, int y, const char *s, tone_t t, int scale)
{
    scale = body(scale);
    ui_text(fb, x + (w - ui_text_w(s, scale)) / 2, y, s, tone(t), scale);
}
void kit_text_c(uint16_t *fb, rect_t r, int y, const char *s, tone_t t) { kit_text_cs(fb, r.x, r.w, y, s, t, KIT_BODY); }
void kit_text_r(uint16_t *fb, int right, int y, const char *s, tone_t t) { ui_text(fb, right - ui_text_w(s, KIT_BODY), y, s, tone(t), KIT_BODY); }
void kit_text_rs(uint16_t *fb, int right, int y, const char *s, tone_t t, int scale)
{
    scale = body(scale);
    ui_text(fb, right - ui_text_w(s, scale), y, s, tone(t), scale);
}
int  kit_width(const char *s) { return ui_text_w(s, KIT_BODY); }
int  kit_paragraph(uint16_t *fb, int x, int y, int w, const char *s, tone_t t) { return ui_wrap(fb, x, y, w, s, tone(t)); }

/* The logo: the name set in block letters at 4x, the game's own look (a lit top, a face, a shaded side),
   three tones of the K_SHOUT role. */
#define C_LOGO_TOP  RGB565(255, 250, 215)
#define C_LOGO_SIDE RGB565(140, 100, 40)
void kit_logo(uint16_t *fb, int x, int w, int y, const char *s)
{
    int sc = 4, tw = ui_text_w(s, sc) + sc * 3 / 4;
    ui_text_3d(fb, x + (w - tw) / 2, y, s, sc, C_LOGO_TOP, C_SHOUT, C_LOGO_SIDE);
}
void kit_logo_tones(uint16_t t[3]) { t[0] = C_LOGO_TOP; t[1] = C_SHOUT; t[2] = C_LOGO_SIDE; }

/* ---------- containers ---------- */

/* A frame with its fill inset 2 px. */
static void box(uint16_t *fb, rect_t r, uint16_t edge, uint16_t fill)
{
    ui_fill(fb, r.x, r.y, r.w, r.h, edge);
    ui_fill(fb, r.x + 2, r.y + 2, r.w - 4, r.h - 4, fill);
}

void kit_panel(uint16_t *fb, rect_t r) { box(fb, r, C_EDGE, C_PANEL); }

void kit_tile(uint16_t *fb, rect_t r, tile_t s)
{
    switch (s) {
    case KT_ON:    box(fb, r, C_TEXT, C_SEL); break;
    case KT_READY: box(fb, r, C_GOOD, RGB565(28, 28, 32)); break;
    case KT_COLD:  box(fb, r, C_PANEL, RGB565(20, 20, 26)); break;
    default:       box(fb, r, C_EDGE, C_DARK); break;
    }
}

void kit_row(uint16_t *fb, int x, int y, int w, int h) { ui_fill(fb, x, y, w, h, C_SEL); }
void kit_blank(uint16_t *fb, int x, int y, int w, int h) { ui_fill(fb, x, y, w, h, RGB565(34, 34, 48)); }
/* (565 pulled apart so a blend of two is one multiply: the fields have gaps for the carries) */
static uint32_t px_ex(uint16_t c) { return (c | (uint32_t)c << 16) & 0x07E0F81Fu; }
static uint16_t px_mix(uint32_t a, uint32_t b, int f)       /* f 0 .. 32: a to b */
{
    uint32_t r = ((a * (uint32_t)(32 - f) + b * (uint32_t)f) >> 5) & 0x07E0F81Fu;
    return (uint16_t)(r | r >> 16);
}
void kit_picture(uint16_t *fb, rect_t r, int w, int h, kit_rows_fn rows)
{
    rect_t c = ui_get_clip();
    int x0 = r.x > c.x ? r.x : c.x, x1 = r.x + r.w < c.x + c.w ? r.x + r.w : c.x + c.w;
    int y0 = r.y > c.y ? r.y : c.y, y1 = r.y + r.h < c.y + c.h ? r.y + r.h : c.y + c.h;
    if (x0 >= x1 || y0 >= y1 || w > 64 || w < 1 || h < 1) return;
    uint16_t a[64], b[64];
    int ra = -1, rb = -1;                                   /* the source rows held */
    for (int y = y0; y < y1; y++) {
        int fy = ((2 * (y - r.y) + 1) * h * 128) / r.h - 128, i0 = fy >> 8, f = (fy & 255) >> 3;
        if (fy < 0) { i0 = 0; f = 0; }
        int i1 = i0 + 1 < h ? i0 + 1 : h - 1;
        if (i0 >= h) { i0 = h - 1; f = 0; }
        if (ra != i0) { if (rb == i0) { memcpy(a, b, sizeof a); ra = rb; } else { rows(i0, a); ra = i0; } }
        if (rb != i1) { rows(i1, b); rb = i1; }
        uint16_t *d = fb + y * SCREEN_W;
        for (int x = x0; x < x1; x++) {
            int fx = ((2 * (x - r.x) + 1) * w * 128) / r.w - 128, j0 = fx >> 8, g = (fx & 255) >> 3;
            if (fx < 0) { j0 = 0; g = 0; }
            int j1 = j0 + 1 < w ? j0 + 1 : w - 1;
            if (j0 >= w) { j0 = w - 1; g = 0; }
            uint16_t top = px_mix(px_ex(a[j0]), px_ex(a[j1]), g), bot = px_mix(px_ex(b[j0]), px_ex(b[j1]), g);
            d[x] = f ? px_mix(px_ex(top), px_ex(bot), f) : top;
        }
    }
}
void kit_stage(uint16_t *fb, rect_t r) { ui_fill(fb, r.x, r.y, r.w, r.h, RGB565(40, 40, 58)); }
void kit_bar(uint16_t *fb, rect_t r) { ui_fill(fb, r.x, r.y, r.w, r.h, C_PANEL); }
void kit_progress(uint16_t *fb, rect_t r, int pct)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    ui_fill(fb, r.x, r.y, r.w, r.h, C_PANEL);
    ui_fill(fb, r.x, r.y, r.w * pct / 100, r.h, C_GOOD);
}
void kit_meter(uint16_t *fb, rect_t r, int pct, tone_t t)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    ui_fill(fb, r.x - 1, r.y - 1, r.w + 2, r.h + 2, C_DARK);
    ui_fill(fb, r.x, r.y, r.w, r.h, C_PANEL);
    ui_fill(fb, r.x, r.y, r.w * pct / 100, r.h, tone(t));
}
void kit_flash(uint16_t *fb, rect_t r) { ui_fill(fb, r.x, r.y, r.w, r.h, C_TEXT); }
void kit_letterbox(uint16_t *fb) { ui_fill(fb, 0, 0, SCREEN_W, SCREEN_H, RGB565(24, 24, 30)); }

/* A landscape from a seed: sky, a hill, grass; dark when there is nothing to show. */
void kit_landscape(uint16_t *fb, rect_t r, uint32_t seed, bool empty)
{
    uint32_t h = seed * 2654435761u;
    uint16_t sky = RGB565(110 + (h & 31), 150 + (h >> 5 & 31), 225), hill = RGB565(70 + (h >> 10 & 31), 120 + (h >> 15 & 63), 70),
             grass = RGB565(60 + (h >> 21 & 31), 150 + (h >> 26 & 31), 60);
    ui_fill(fb, r.x, r.y, r.w, r.h, sky);
    ui_fill(fb, r.x + 12 + (int)(h >> 3 & 31), r.y + 34 - (int)(h >> 8 & 7), 36, 36, hill);
    ui_fill(fb, r.x, r.y + 52, r.w, 18, grass);
    if (empty) ui_fill(fb, r.x, r.y, r.w, r.h, RGB565(30, 30, 40));
}

void kit_badge(uint16_t *fb, rect_t r, const char *s, tone_t t, int scale)
{
    scale = body(scale);
    int w = ui_text_w(s, scale), h = 9 * scale;
    ui_fill(fb, r.x + r.w - w - 6, r.y + r.h - h, w + 6, h, C_DARK);
    ui_text(fb, r.x + r.w - w - 3, r.y + r.h - h + 2 * scale, s, tone(t), scale);
}

/* ---------- headers, footers, scrolling ---------- */

void kit_title(uint16_t *fb, rect_t r, const char *title, const char *status, tone_t status_tone)
{
    ui_text(fb, r.x + 8, r.y + 6, title, C_TITLE, KIT_BODY);
    if (!status) return;
    int sw = ui_text_w(status, KIT_BODY);
    if (r.x + 8 + ui_text_w(title, KIT_BODY) + 12 < r.x + r.w - 8 - sw)
        ui_text(fb, r.x + r.w - 8 - sw, r.y + 6, status, tone(status_tone), KIT_BODY);
}

void kit_tabs(uint16_t *fb, rect_t r, const char *const *labels, int n, int on)
{
    int w = 0;
    for (int i = 0; i < n; i++) w += ui_text_w(labels[i], KIT_BODY);
    int gap = n > 1 ? (r.w - 16 - w) / (n - 1) : 0, x = r.x + 8;
    if (gap > 24) { gap = 24; x = r.x + (r.w - w - gap * (n - 1)) / 2; }
    for (int i = 0; i < n; i++) {
        int tw = ui_text_w(labels[i], KIT_BODY);
        ui_text(fb, x, r.y + 5, labels[i], i == on ? C_TITLE : C_MUTED, KIT_BODY);
        if (i == on) ui_fill(fb, x, r.y + 18, tw, 2, C_TITLE);
        x += tw + gap;
    }
    ui_fill(fb, r.x + 4, r.y + 21, r.w - 8, 1, C_EDGE);
}

void kit_footer(uint16_t *fb, rect_t r, int y, const char *act, bool act_ok, const char *go)
{
    ui_text(fb, r.x + 8, y, act, act_ok ? C_MUTED : C_DIM, KIT_BODY);
    if (go) ui_text(fb, r.x + 8, y + KIT_LINE, go, C_TITLE, KIT_BODY);
}

void kit_scrollbar(uint16_t *fb, int x, int y, int h, int top, int vis, int total)
{
    ui_fill(fb, x, y, 3, h, RGB565(50, 50, 66));
    ui_fill(fb, x, y + h * top / total, 3, h * vis / total, C_MUTED);
}

void kit_more(uint16_t *fb, int x, int y, bool up, tone_t t) { ui_arrow(fb, x, y, up, tone(t)); }

/* ---------- flowing text ---------- */

void kit_text_clip(uint16_t *fb, int x, int y, int w, const char *s, tone_t t)
{
    char b[64];
    int len = 0;
    while (s[len] && len < 60) { b[len] = s[len]; len++; }
    b[len] = 0;
    bool cut = s[len] != 0;
    while (len > 0 && ui_text_w(b, KIT_BODY) > w) { b[--len] = 0; cut = true; }
    if (cut && len > 2) b[len - 1] = b[len - 2] = '.';
    ui_text(fb, x, y, b, tone(t), KIT_BODY);
}

#define FLOW_EDGE 14                                    /* kept free at the right for the scroll bar and its arrows */
static int flow_vis(const kit_flow_t *f) { return f->r.h / KIT_LINE; }

void kit_flow_begin(kit_flow_t *f, uint16_t *fb, rect_t r, int top)
{
    f->fb = fb; f->r = r; f->top = top; f->row = 0; f->a = f->b = -1; f->hi = false;
}

static void flow_put(kit_flow_t *f, tone_t t, const char *s, bool centre)
{
    int w = f->r.w - FLOW_EDGE, vis = flow_vis(f);
    char line[80];
    while (*s) {
        while (*s == ' ') s++;
        if (!*s) break;
        int n = 0, cut = 0;                             /* longest prefix that fits, at a space */
        while (s[n] && n < 79) {
            line[n] = s[n];
            line[n + 1] = 0;
            if (ui_text_w(line, KIT_BODY) > w) break;
            n++;
            if (!s[n] || s[n] == ' ') cut = n;
        }
        if (!cut) cut = n ? n : 1;                      /* one long word: break it */
        for (int i = 0; i < cut; i++) line[i] = s[i];
        line[cut] = 0;
        if (f->hi) { if (f->a < 0) f->a = f->row; f->b = f->row + 1; }
        if (f->fb && f->row >= f->top && f->row < f->top + vis) {
            int y = f->r.y + (f->row - f->top) * KIT_LINE;
            if (f->hi) kit_row(f->fb, f->r.x - 4, y - 1, f->r.w - FLOW_EDGE + 8, KIT_LINE);
            ui_text(f->fb, centre ? f->r.x + (w - ui_text_w(line, KIT_BODY)) / 2 : f->r.x, y, line, tone(t), KIT_BODY);
        }
        f->row++;
        s += cut;
    }
}

void kit_flow(kit_flow_t *f, tone_t t, const char *s) { flow_put(f, t, s, false); }
void kit_flow_c(kit_flow_t *f, tone_t t, const char *s) { flow_put(f, t, s, true); }
void kit_flow_gap(kit_flow_t *f, int rows) { f->row += rows; }
void kit_flow_hi(kit_flow_t *f, bool on) { f->hi = on; }

int kit_flow_fit(const kit_flow_t *f, int top)
{
    int vis = flow_vis(f), max = f->row > vis ? f->row - vis : 0;
    if (f->a >= 0) {
        if (f->b > top + vis) top = f->b - vis;
        if (f->a < top) top = f->a;
    }
    return top < 0 ? 0 : top > max ? max : top;
}

int kit_flow_end(kit_flow_t *f)
{
    int vis = flow_vis(f);
    if (f->fb && f->row > vis) {
        kit_scrollbar(f->fb, f->r.x + f->r.w - 3, f->r.y, vis * KIT_LINE, f->top, vis, f->row);
        if (f->top > 0) kit_more(f->fb, f->r.x + f->r.w - 14, f->r.y, true, K_MUTED);
        if (f->top + vis < f->row) kit_more(f->fb, f->r.x + f->r.w - 14, f->r.y + vis * KIT_LINE - 7, false, K_MUTED);
    }
    return f->row;
}

/* ---------- things ---------- */

void kit_item(uint16_t *fb, int x, int y, int id, look_t look)
{
    if (look == KI_DIM) ui_item_dim(fb, x, y, id);
    else if (look == KI_SHADOW) ui_item_shadow(fb, x, y, id);
    else ui_item(fb, x, y, id);
}

void kit_slot(uint16_t *fb, int x, int y, const slot_t *s, bool hi) { ui_slot(fb, x, y, s, hi); }
void kit_slot_pop(uint16_t *fb, int x, int y, const slot_t *s, bool hi, int lift) { ui_slot_lift(fb, x, y, s, hi, lift); }

void kit_count(uint16_t *fb, int x, int y, int n)
{
    char b[8];
    ui_fmt(b, sizeof b, "%d", n);
    ui_text(fb, x + 20 - ui_text_w(b, KIT_BODY), y + 8, b, C_TEXT, KIT_BODY);
}

int kit_chip(uint16_t *fb, int x, int y, int id, const char *s, tone_t t)
{
    if (fb) {
        ui_item(fb, x, y, id);
        ui_text(fb, x + 18, y + 4, s, tone(t), KIT_BODY);
    }
    return 18 + ui_text_w(s, KIT_BODY);
}

static uint16_t art_col(char c)
{
    switch (c) {
    case 'r': return RGB565(200, 60, 50);
    case 'w': return RGB565(240, 230, 210);
    case 'd': return RGB565(120, 80, 40);
    case 'p': return RGB565(190, 190, 195);
    case 'f': return RGB565(235, 70, 60);
    case 's': return RGB565(255, 215, 70);
    case 'g': return RGB565(140, 142, 150);
    case 'm': return RGB565(80, 150, 60);
    case 'k': return RGB565(70, 70, 80);
    case 'o': return RGB565(45, 90, 40);
    case 'e': return RGB565(15, 15, 20);
    case 'n': return RGB565(190, 150, 100);
    case 'q': return RGB565(230, 150, 160);
    case 'c': return RGB565(100, 200, 215);
    case 'l': return RGB565(150, 205, 90);
    case 'h': return RGB565(110, 120, 135);
    case 'a': return RGB565(170, 60, 40);
    default:  return RGB565(80, 140, 230);
    }
}

void kit_pixmap(uint16_t *fb, int x, int y, const char *const rows[8])
{
    for (int v = 0; v < 8; v++)
        for (int u = 0; u < 8; u++)
            if (rows[v][u] != '.') ui_fill(fb, x + u * 2, y + v * 2, 2, 2, art_col(rows[v][u]));
}

void kit_pixmap16(uint16_t *fb, int x, int y, const char *const rows[16], look_t look)
{
    for (int v = 0; v < 16; v++)
        for (int u = 0; u < 16; u++)
            if (rows[v][u] != '.') ui_fill(fb, x + u, y + v, 1, 1, look == KI_SHADOW ? RGB565(34, 28, 44) : look == KI_DIM ? RGB565(100, 100, 110) : art_col(rows[v][u]));
}

/* The arrow, in 2 px pixels: drawn straight up, a little right and half right;
 * the 16 ways are those turned and mirrored (pixel art doesn't rotate
 * cleanly). Bit 8 = the left column. */
#define ARROW_N 9
static const uint16_t arrow_art[3][ARROW_N] = {
    {0x010, 0x038, 0x07c, 0x0fe, 0x1ff, 0x038, 0x038, 0x038, 0x038},
    {0x008, 0x01c, 0x03e, 0x07f, 0x0f8, 0x038, 0x038, 0x070, 0x070},
    {0x03f, 0x01f, 0x00f, 0x01f, 0x03b, 0x071, 0x0e0, 0x1c0, 0x080},
};

void kit_compass(uint16_t *fb, int x, int y, int way, tone_t tn)
{
    const int n = ARROW_N - 1;
    const uint16_t *art = arrow_art[way % 4 == 3 ? 1 : way % 4];
    uint16_t c = tone(tn);
    for (int pass = 0; pass < 2; pass++)
        for (int j = 0; j <= n; j++)
            for (int i = 0; i <= n; i++) {
                int u = i, v = j, t;
                for (int q = 0; q < way / 4; q++) { t = u; u = v; v = n - t; }   /* undo the quarter turns */
                if (way % 4 == 3) { t = u; u = n - v; v = n - t; }               /* mirrored: up <-> right */
                if (art[v] >> (n - u) & 1)
                    ui_fill(fb, x + i * 2 + (pass ? 0 : 1), y + j * 2 + (pass ? 0 : 1), 2, 2, pass ? c : RGB565(20, 20, 24));
            }
}

/* A marker standing in the world: an 8 x 8 picture at 2 px on a dark plate with a gold ring (so it reads over snow,
 * sand, grass, water and cave dark alike), a small label under it (over it low on the screen, so it stays off the
 * HUD) and, when it is pinned to a screen edge, a chevron on each edge it sits on, pointing out. */
#define PIN_PLATE 20
#define PIN_LABEL 16
static void pin_chevron(uint16_t *fb, int x, int y, int dir)       /* 7 x 4, 1 px; dir 0 up, 1 right, 2 down, 3 left; (x, y) its top left */
{
    uint16_t c = tone(K_TITLE);
    for (int pass = 0; pass < 2; pass++)
        for (int r = 0; r < 4; r++) {
            int n = 1 + 2 * r, a = 3 - r;                          /* row r of a point up: n wide, from a */
            int o = pass ? 0 : 1;
            uint16_t col = pass ? c : RGB565(20, 20, 24);
            switch (dir) {
            case 0: ui_fill(fb, x + o + a, y + o + r, n, 1, col); break;
            case 2: ui_fill(fb, x + o + a, y + o + 3 - r, n, 1, col); break;
            case 1: ui_fill(fb, x + o + 3 - r, y + o + a, 1, n, col); break;
            default: ui_fill(fb, x + o + r, y + o + a, 1, n, col); break;
            }
        }
}

rect_t kit_pin(uint16_t *fb, int cx, int cy, const char *const art[8], const char *label, int edge)
{
    int lw = ui_text_w(label, KIT_BODY) + 6;
    int lx = cx - lw / 2;
    if (lx < 2) lx = 2;
    if (lx > SCREEN_W - 2 - lw) lx = SCREEN_W - 2 - lw;
    int px = cx - PIN_PLATE / 2, py = cy - PIN_PLATE / 2;
    int ly = cy > 145 ? py - 1 - PIN_LABEL : py + PIN_PLATE + 1;
    int x0 = px - ((edge & 1) ? 6 : 0), x1 = px + PIN_PLATE + ((edge & 2) ? 6 : 0);
    int y0 = py - ((edge & 4) ? 6 : 0), y1 = py + PIN_PLATE + ((edge & 8) ? 6 : 0);
    if (lx < x0) x0 = lx;
    if (lx + lw > x1) x1 = lx + lw;
    if (ly < y0) y0 = ly;
    if (ly + PIN_LABEL > y1) y1 = ly + PIN_LABEL;
    rect_t r = {(int16_t)x0, (int16_t)y0, (int16_t)(x1 - x0), (int16_t)(y1 - y0)};
    if (!fb) return r;
    if (edge & 4) pin_chevron(fb, cx - 3, py - 4, 0);
    if (edge & 8) pin_chevron(fb, cx - 3, py + PIN_PLATE, 2);
    if (edge & 1) pin_chevron(fb, px - 4, cy - 3, 3);
    if (edge & 2) pin_chevron(fb, px + PIN_PLATE, cy - 3, 1);
    ui_fill(fb, px, py, PIN_PLATE, PIN_PLATE, RGB565(240, 200, 60));
    ui_fill(fb, px + 1, py + 1, PIN_PLATE - 2, PIN_PLATE - 2, RGB565(30, 30, 50));
    kit_pixmap(fb, px + 2, py + 2, art);
    ui_fill(fb, lx, ly, lw, PIN_LABEL, RGB565(30, 30, 50));
    ui_text(fb, lx + 3, ly + 1, label, tone(K_TEXT), KIT_BODY);
    return r;
}

void kit_label(uint16_t *fb, int x, int y, int w, int h)
{
    ui_fill(fb, x, y, w, h - 2, RGB565(30, 30, 50));
    ui_fill(fb, x, y + h - 4, w, 2, RGB565(240, 200, 60));
}
