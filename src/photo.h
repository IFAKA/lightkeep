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
void camera_open(void);                    /* the camera: selfie, eyes or map (pause menu) */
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

#endif /* LK_PHOTO_H */
