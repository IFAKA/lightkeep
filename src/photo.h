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
#ifndef MAX_PHOTOS                         /* per world, on flash (140 B each); the oldest goes when it is full */
#define MAX_PHOTOS 999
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
void photo_rec_cancel(void);               /* the camera was left (or the album reset) while a photo's shell was being recorded */
bool photo_has_thumb(int slot);
int  photos_in(int slot);                  /* a saved world's photos, read from flash (none loaded) */
void photo_note(int x, int y, int z, int old);      /* a block is about to change */
bool photo_pending_view(uint16_t *fb, int y0, int y1);   /* a photo's world is being made, or the live one comes back: the view rows y0..y1 drawn as its picture (true) */
uint32_t photo_pending_sig(void);          /* what that picture is (0: the world is drawn) */
#ifdef LK_DEV
extern bool photo_noshell;                 /* tests: open every photo the old way (its journal, a world made over frames) */
int photo_shells(void);                    /* tests: photos whose shell is stored; photo_rec_busy: one is being recorded or written */
bool photo_rec_busy(void);
extern int photo_shell_last, photo_shell_cells;   /* tests: the last shell's bytes (0: too big or over a table) and the cells it holds */
extern bool photo_no_rec;                  /* tests: set, a photo is taken with no shell (its medium picture is grabbed live) */
int photo_smalls(void);                    /* tests: photos with a small picture */
#endif
void photos_settle(void);                  /* the world being made, now (tests) */
bool photos_loading(void);                 /* a photo's (or the live) world is being made */
void photos_live(void);                    /* the live world back, if a photo is showing */
void photos_clear(void);                   /* forget the album in RAM (not on flash) */
void photos_erase(int slot);               /* the world in this slot is gone: so are its photos */
bool photos_write(void);                   /* before a save commits: the album's newest journal entries */
void photos_read(void);                    /* a world was loaded: open its album */
size_t photos_ram(void);
bool photo_title(int k, eye_t *e, uint32_t *tod);   /* the k-th newest photo but maps (album loaded): its eye and time */

#endif /* LK_PHOTO_H */
