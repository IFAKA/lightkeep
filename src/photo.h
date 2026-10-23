/*
 * photo.h - what photo.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_PHOTO_H
#define LK_PHOTO_H

/* ---------- the camera and the photo wall (photo.c) ---------- */
typedef struct {
    float   x, y, z, yaw, pitch;           /* the eye */
    bool    me;                            /* the player is in the picture: */
    float   mx, my, mz, myaw;              /* standing here, facing this way */
    uint8_t hat;                           /* wearing this */
    float   th;                            /* the lens: tan of half the view's width (the map: half its width in blocks) */
    bool    map;                           /* the map view: all rays one way (isometric), only the cells in box */
    int16_t box[6];                        /* x0, y0, z0, x1, y1, z1 (x1, y1, z1 left out) */
} eye_t;
#ifndef MAX_PHOTOS                         /* per world, on flash (144 B and a 3,840 B shell sector each); the oldest goes when it is full */
#define MAX_PHOTOS 64
#endif
void view_eye(eye_t *e);                   /* the player's eyes, the camera, or a photo's */
void map_eye(eye_t *e, float cx, float cz, int half, float yaw, float el);   /* the map view of the cells around cx, cz */
extern const eye_t *eye_over;              /* set (the map tool): the view instead of view_eye's */
void camera_open(void);                    /* the camera: the free view or the eyes (pause menu) */
void photos_open(void);                    /* the album: a grid of its photos (pause menu) */
void photos_open_newest(void);             /* the photo wall, on the newest */
void photo_update(const input_t *in, int dx, int dy);
void photo_render(uint16_t *fb);
bool photo_grab_begin(void);               /* a frame starts: grab its view for a photo's small pictures? (it redraws all of it) */
void photo_grab_rows(const uint16_t *fb, int y0, int y1);   /* view rows y0..y1 are drawn (top to bottom) */
void photo_grab_end(void);                 /* the frame is out: the pictures are complete */
rect_t photo_rect(void);
uint32_t photo_sig(void);
int  photos_count(void);
int  photo_season(void);                   /* the season of the photo on screen, -1 none */
bool photo_pose(int k, float pose[5], int *season);   /* the k-th photo's camera and season (false: none, or a map) */
bool photo_thumb(int slot, uint16_t *fb, int x, int y);   /* draw a world's newest photo, 86 x 70; false = none */
void photos_leave(void);                   /* close the photo wall (the title's: its world again) */
bool photo_has_thumb(int slot);
int  photos_in(int slot);                  /* a saved world's photos, read from flash (none loaded) */
bool photo_pending_view(uint16_t *fb, int y0, int y1);   /* the live world is coming back: the view rows y0..y1 drawn as a dark panel (true) */
uint32_t photo_pending_sig(void);          /* what that picture is (0: the world is drawn) */
#ifdef LK_DEV
int photo_shells(void);                    /* tests: photos whose shell is stored; photo_rec_busy: one is being recorded or written */
bool photo_rec_busy(void);
int photo_film_rows(void);                 /* the rows of the camera's film (the small picture, SH = 40 when whole) shown now; tests */
int photo_develop_pct(void);               /* the camera's bar: 0 .. 100 from the click to the shell stored (100 while "saved" shows); tests */
extern int photo_shell_last, photo_shell_cells, photo_shell_cut;   /* tests: the last shell's bytes, the cells it holds, the items its limits left out (0 for an ordinary picture) */
extern int photo_retries, photo_refused, photo_shows, photo_shell_opens;   /* tests: flash writes tried again, clicks the shutter was not ready for, photos shown, of them opened from a shell (all) */
bool photo_dev_clone(uint32_t tod);        /* tests: a photo like the newest (its real shell) with this time of day, stored as a taken one: albums of many without drawing each */
int photo_smalls(void);                    /* tests: photos with a small picture */
#endif
void photos_settle(void);                  /* the world being made, now (tests) */
bool photo_wall(void);                                  /* the grid is up: the view behind it is a flat wall */
void photos_tick(void);                                 /* every update: the live world coming back is settled under any screen */
bool photos_hold(void);                                 /* play waits: the live world is not back yet */
bool photos_loading(void);                 /* the live world is coming back (settles it when it is in: update only) */
bool photo_coming_back(void);              /* the same question, read only (the draw's screen fade) */
void photos_live(void);                    /* the live world back, if a photo is showing */
void photos_clear(void);                   /* forget the album in RAM (not on flash) */
void photos_erase(int slot);               /* the world in this slot is gone: so are its photos */
void photos_read(void);                    /* a world was loaded: open its album */
size_t photos_ram(void);
bool photo_title(int k, eye_t *e, uint32_t *tod);   /* the k-th newest photo but maps (album loaded): its eye and time */

#endif /* LK_PHOTO_H */
