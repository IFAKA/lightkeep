/*
 * render.h - what render.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_RENDER_H
#define LK_RENDER_H

/* ---------- rendering (render.c) ---------- */
typedef struct { int b, x, y, z, side, t, wh, flow; } hit_t;   /* wh: water height in 1/16 (16: full); flow: see render.c */
void render_init(void);
uint16_t render_sky_at(int y);             /* the sky's colour on screen row y, as drawn (a gradient by elevation) */
void render_fog_info(int *t0, uint16_t *c);   /* tests: where the view's fog starts (ray depth) and its colour */
void render_creature_tones(int type, uint8_t lit[3], uint8_t shade[3]);   /* tests: its body's colour in the light and in shadow */
void render_creature_info(int type, int *tw, int *th, float *bw, float *bh, int *frames);   /* tests: texels, blocks, frames */                    /* textures and sprites */
void cam_setup(void);
void render_rows(uint16_t *fb, int y0, int y1);   /* screen rows of the 3D view */
void render_gov_step(void);                /* before a frame is planned: the governor reads the last frame's rays and may change the picture's level (LK_GOV) */
extern uint8_t gov_lvl;                    /* the picture's level now: 0 is the full one (it is part of the view's signature: a change redraws it) */
int  render_gov_cols(int lo, int hi);      /* how many columns of a job (the arrival's ring) this frame can take besides its picture: lo when the governor has no room, hi when it has plenty (LK_GOV; hi without it) */
void render_gov_info(int *lvl, uint32_t *est, uint32_t *bud);   /* the level now, what the last whole frame implied it costs and the budget, in instructions (all 0 without LK_GOV) */
void render_gov_nondraw(uint32_t *upd, uint32_t *spi);          /* what the budget holds back for the frame's non-draw time: the update with the plan, the cores' SPI wait (peak held, instructions at 4.4 cycles) */
void render_gov_forget(void);              /* the view is another one (a new world, a jump): what the governor learnt of its model's error is dropped (LK_GOV) */
void render_gov_back(void);                /* a whole redraw is coming that nothing looked at (the camera's flash): back to the level that last fitted */
void render_frame(bool whole);             /* a frame starts drawing (whole: all of the view) */
int fade_scale(int k);                     /* view_fade's k (0..30) as a scale565 factor */
void view_fade(uint16_t *fb, int y0, int y1, int k);   /* those rows toward black: k of 30 is how much is left (0 = black) */
void view_weather(uint16_t *fb, int y0, int y1);   /* rain or snow over those rows, while a front is over you */
void view_boat(uint16_t *fb, int y0, int y1);   /* the boat, over those rows of the finished view */
void view_hurt(uint16_t *fb, int y0, int y1, int k);   /* a hit: those rows' edges toward red, k of 32 at the rim */
enum { PING_HUNT, PING_BARK, PING_SCOLD, PING_GUSH, NPING };   /* what a ping says: a hunter's growl, hoot or waking; a fox's bark in the dark; a bird's scold; water breaking through */
void ping_at(int kind, float x, float y, float z);   /* a sound that says "act" came from here: its sign is drawn about a second, sound on or off (within 16 blocks, as the sound is heard) */
void ping_tick(void);                      /* a frame of play: they fade */
void ping_clear(void);
int  ping_kinds(void);                     /* (tests) bit k set: a ping of kind k showing */
int  ping_live(void);                      /* (tests) pings showing now */
uint32_t ping_sig(void);                   /* changes every frame a ping lives: the view is redrawn */
void view_pings(uint16_t *fb, int y0, int y1);   /* the pings over those rows (the edge toward each glows; a ring where it is) */
#ifdef LK_DEV
extern bool ping_off;                      /* (tests) draw none */
#endif
void pick(float reach, hit_t *h);                 /* the block under the crosshair */
void pick_wet(float reach, hit_t *h);             /* the same, but water counts as a block */
float ray_free(float x, float y, float z, float dx, float dy, float dz, float maxd);   /* blocks to the first solid */
size_t render_ram(void);
int render_plume_cols(void);               /* (tests) the sky columns a smoke column (a fire's, a hearth's) covers in the last frame */
uint32_t render_water_sig(void);           /* moving water in view: changes as it moves, else 0 */
int render_row_h(void);                     /* a redrawn rectangle starts and ends on multiples of this from VY */
/* Block textures: a palette per block (AIR has none), its texels 1-byte indices into it.
 * A made block's 256 texels are its four 8x8 faces; a grown one's (ground, leaves, wood: render_tex.c) are one 16x16
 * tile, laid by the world. Read with TEXC (any block's face as 8x8: icons, bits, tests), write with tex_set.
 * TEX_PAL: 1,946 colours at most over the seasons (measured), and room. */
#define TEX_PAL 2960
extern uint8_t  tex[NBLOCK - 1][4][8][8];
extern uint16_t tex_pal[TEX_PAL], tex_off[NBLOCK - 1];
uint16_t tex8(int b, int f, int v, int u);
#define TEXC(b, f, v, u) tex8(b, f, v, u)
void tex_set(int b, int f, int v, int u, uint16_t c);
uint16_t scale565(uint16_t c, int k);
void render_wet(int w);                    /* the open land soaked by rain: 0 dry .. 255 (climate_ground_wet) */
void render_season(int s);                 /* grass and leaves as in that season (cheap; nothing if unchanged) */
void fx_break(int x, int y, int z, int b);  /* bits of a broken block fly out */
void fx_splash(float x, float y, float z);  /* drops thrown up from water (fish.c) */
bool render_project(float x, float y, float z, int *sx, int *sy);   /* a point's screen pixel (the last frame's view) */
void fx_gift(float x, float y, float z, uint16_t c);   /* bits of a gift hop up and fly to the player (c: their colour) */
void fx_body(float x, float y, float z, int drip);   /* your breath (0: a puff rises) or a drip off you (1: falls) */
void fx_smoke(int x, int y, int z, int wind);   /* a wildfire's smoke rises from a cell, leaning downwind (wind: -1, 0, 1 in x) */
void fx_glint(int x, int y, int z, int tone);   /* bits of light rise from a cell (0: a trap's, 1: a tame creature's gold, 2: food to a hungry eye) */
void fx_tick(void);                        /* every frame of play */
uint32_t fx_sig(void);                     /* bits in the air: the view redraws */
uint32_t weather_sig(void);                /* rain or snow falling over the view: it redraws */

/* ---------- the eye (render.c draws what it sees) ---------- */
typedef struct {
    float   x, y, z, yaw, pitch;           /* the eye */
    bool    me;                            /* the player is in the picture: */
    float   mx, my, mz, myaw;              /* standing here, facing this way */
    float   th;                            /* the lens: tan of half the view's width (the map: half its width in blocks) */
    bool    map;                           /* the map view: all rays one way (isometric), only the cells in box */
    int16_t box[6];                        /* x0, y0, z0, x1, y1, z1 (x1, y1, z1 left out) */
} eye_t;
void view_eye(eye_t *e);                   /* the player's eyes, or the title's camera (lightkeep.c) */
void map_eye(eye_t *e, float cx, float cz, int half, float yaw, float el);   /* the map view of the cells around cx, cz (render.c) */
extern const eye_t *eye_over;              /* set (the map tool): the view instead of view_eye's */

void draw_creature(uint16_t *fb, int x, int y, int sc, int type, const pet_t *pet, bool shadow);   /* type 0 = the player; pet: a pet's own looks, NULL a typical wild one */

#ifdef LK_DEV
/* Frame capture (developer builds only; checks/hal_capture.c). Set render_cap_ray and every ray the draw traces reports itself; render_cap_sprite
   gets each ray a creature or a thing in hand covers. path: 0 sky or fog (nothing hit), 1 real blocks, 2 far view's height grid, 4 water;
   t: hit distance in blocks * ONE; k: light 0..32 (sun shadow, ambient occlusion, cloud shade in it); shadow: 0 no sun march, 1 lit, 2 shadowed. */
typedef struct { int i, j, path, t, k, shadow, steps, far_steps, marches; uint16_t raw; } cap_ray_t;
extern void (*render_cap_ray)(const cap_ray_t *r);
extern void (*render_cap_sprite)(int i, int j);
extern bool render_exact;                  /* every ray its own colour, no shared patches (tests that diff two frames) */
extern bool render_cap_nohud;              /* the frame without the HUD, the crosshair and the toasts */
#endif

#endif /* LK_RENDER_H */
