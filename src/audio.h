/*
 * audio.h - what audio.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_AUDIO_H
#define LK_AUDIO_H

/* ---------- sound (audio.c) ---------- */
enum {
    SFX_DIG, SFX_BREAK, SFX_PLACE, SFX_STEP, SFX_HURT, SFX_MOB_HURT, SFX_GROWL, SFX_EAT,
    SFX_PICKUP, SFX_CRAFT, SFX_GOAL, SFX_CLICK, SFX_OK, SFX_SPLASH, SFX_TOOL_BREAK, SFX_DEATH,
    SFX_OINK, SFX_SWING, SFX_CHEST, SFX_ALBUM, SFX_LOVE, SFX_BOOP, SFX_SQUEAK, SFX_SHUTTER, SFX_WADE, SFX_GUSH, SFX_DOOR,
    SFX_WONDER, SFX_LIGHT, SFX_WIND, SFX_BELL, SFX_BELL_GEM, SFX_HOOT,
    SFX_DIG_STONE, SFX_DIG_WOOD, SFX_DIG_SOFT, SFX_DIG_LEAF, SFX_BREAK_STONE, SFX_BREAK_WOOD, SFX_BREAK_SOFT, SFX_BREAK_GLASS,
    SFX_ORE, SFX_ORE_GEM, SFX_STAR, SFX_TRAVEL,
    SFX_BIRD, SFX_CRICKET, SFX_LAP, SFX_WIND_FAR, SFX_MOOD,   /* the ambience (ambience_tick) */
    SFX_BACK, SFX_NO, SFX_STEP_STONE, SFX_STEP_WOOD, SFX_STEP_GRAVEL, SFX_STEP_LEAF, SFX_VANISH, SFX_DUSK, SFX_DAWN,
    SFX_DOOR_SHUT, SFX_POUR, SFX_SCOOP,
    SFX_THUNDER, SFX_ROOF,                       /* a storm's roll far off; rain tapping on a roof overhead */
    SFX_RAIN,                                    /* the ambience: a front over you (climate.c) */
    SFX_STEP_DIRT, SFX_STEP_SAND, SFX_STEP_SNOW, SFX_STEP_ICE,   /* the ground, each by its own grains or modes (sfx_ground) */
    SFX_DIG_GRASS, SFX_DIG_SAND, SFX_DIG_GRAVEL, SFX_DIG_SNOW, SFX_DIG_ICE,
    SFX_BREAK_GRASS, SFX_BREAK_SAND, SFX_BREAK_GRAVEL, SFX_BREAK_SNOW, SFX_BREAK_LEAF, SFX_BREAK_ICE,
    SFX_SWIM, SFX_STREAM,                        /* a stroke through water; running water near (both by sfx_water's depth and speed) */
    SFX_YIP,                                     /* a fox's bark */
    SFX_WINGS,                                   /* a bird flying up: a whirr of wing beats (small.c) */
    SFX_SCOLD,                                   /* a bird's alarm at a hunter: a harsh chatter (small.c) */
    SFX_PLIP, SFX_PLUNK, SFX_REEL, SFX_CAST, SFX_SNAP,   /* fishing (fish.c): a rise or a nibble; the take; the reel's click; a cast; the line breaking */
    SFX_FROG,                                    /* the ambience: a frog calling from water near on a warm night (small.c small_pond) */
    SFX_HERON, SFX_BAT,                          /* a heron's croak (small.c: flushed, or at dusk); a bat's ticks and wing flutter (small.c, at night) */
    SFX_DRIP, SFX_CAVECRIK, SFX_HOLLOW,          /* under the ground (cave_ambience): a drip, a cave cricket's chirps, the air's tone at a mouth */
#ifdef LK_HOTEL                                  /* HOTEL (games/hotel/play.c, audio.c hotel_ambience): no music; the building's own sounds */
    SFX_H_CARPET, SFX_H_HUM, SFX_H_DOOR, SFX_H_WEDGE, SFX_H_BELL,   /* a step on carpet; a floor's room hum; a door; the wedge driven in; the bell tool */
    SFX_H_GLINT, SFX_H_FLASK, SFX_H_WARM,        /* the mirror, the flask, the warmer used (and the signs of light, smell and heat: the same voices, faint, from the creature's room) */
    SFX_H_LAMP, SFX_H_CLOCK,                     /* the wrong things: a lamp that hums off-colour; a clock that ticks too fast */
    SFX_H_PLATE, SFX_H_GATE, SFX_H_DOWN, SFX_H_UP, SFX_H_PAIR, SFX_H_LURE,   /* a team (party.c): the plate pressed; the heavy gate opening or shutting; a friend caught; a friend up again; a pair creature fleeing two lights; a decoy tended */
    SFX_H_LOCKER,                                /* the lobby's locker: a soft hum that rises as you come near (play.c) */
#endif
    NSFX
};
void sfx_block(int b, int what, uint32_t r);   /* a block's own sound: what 0 dig, 1 break, 2 place; r: a little variety */
void sfx(int id);
void sfx_pitch(int id, int semi);          /* the same sound, semi semitones higher (lower if < 0): unpitched sounds only */
void sfx_degree(int id, int steps);        /* a pitched sound, steps up the key's scale (runs, the bell's nearness) */
void sfx_thunder(float gain, int semi);    /* a thunder at gain, semi semitones off (storm.c: delayed by distance) */
void sfx_soft(int id, float gain);          /* a sound at a fraction of its level: a pickup under the break that made it */
bool sfx_at(int id, float x, float y, float z);   /* from a place: full within 2 blocks, silent from 16 */
void sfx_at_pitch(int id, int semi, float x, float y, float z);   /* from a place, semi semitones off */
/* What the ground is like where a block's next sounds are made (bits): its own sound changes with it. */
enum { G_WET = 1, G_SOAK = 2, G_DRY = 4, G_FROZEN = 8, G_BITTER = 16, G_DEAD = 32, G_SNOWED = 64 };
/* wet: a film of water (bubbles in it); soak: mud (big bubbles, the suck of a lifted foot); dry: brittle (more,
   brighter grains); frozen: the water in it ice (crisp, hard); bitter: under about -10 C (snow squeaks); dead: rotten
   wood, withered plants; snowed: snow lies on it (the step is in the snow) */
void sfx_ground(int g);                     /* before a block's sounds (sfx_block, sfx_step) */
void sfx_water(int depth, float speed, bool under);   /* before a water sound: depth in blocks (0 a film .. 8), speed 0 still .. 1 rushing, head under */
void sfx_voice(int id, int semi, int open, float x, float y, float z);   /* a wild one's call: semi off, open 0 purer .. 15 buzzier (kind_voice) */
void sfx_step(int b);                      /* a step on block b */
void audio_init(void);
void audio_dice(uint32_t seed);             /* tests: set the sound's dice, so two states of a sound compare with the same throws */
void audio_space(int sp);                  /* the echo's space: 0 open, 1 room, 2 cave */
void audio_key(int *tonic, int *mode);     /* the key of the moment: MIDI tonic, mode (0 major, 1 mixolydian, 2 dorian, 3 minor) */
uint8_t audio_level_next(uint8_t s);       /* the settings' MUSIC / SOUND levels: OFF, LOW, MID, HIGH */
const char *audio_level_name(uint8_t s);
void audio_fade(int k32);                  /* the whole mix at k32 / 32 (the screen's fade: sound goes dark with the picture) */
void music_tick(bool night, int season);   /* season: the one shown */
int  music_notes(int8_t *idx, uint8_t *dur, uint8_t *first, int max, int *tonic);   /* tests: the piece composed (first: a phrase starts) */
int  music_test_piece(bool night, bool tense, uint32_t seed);
bool music_playing(void);
void audio_test_tone(int wave, float duty, float hz, int ms, int vol);
extern void (*audio_spy)(int wave, float f0, float f1, int pitched);
const uint8_t *music_scale(int season, bool night);   /* the five steps of the moment's pentatonic */
void music_welcome(void);                  /* a world opened again: three rising notes */
enum { AMB_BIRD, AMB_CRICKET, AMB_LAP, AMB_WIND, AMB_MOOD, AMB_RAIN, AMB_THUNDER, AMB_ROOF, AMB_STREAM, AMB_SWIM, AMB_FROG, AMB_HERON, AMB_HERON_CALL, AMB_BAT, AMB_DRIP, AMB_CAVECRIK, AMB_HOLLOW, NAMB };
#ifdef LK_HOTEL
void hotel_ambience(uint32_t frame, int floor, bool roof);   /* the hotel's bed: its room hum (by floor), a far drip now and then; on the roof, wind */
int  hotel_hum_hz(int floor);              /* the hum's pitch on a floor */
#endif
void ambience_tick(uint32_t frame);        /* the world's own sounds now and then: birds, crickets, water, wind, the cave's mood */
int  ambience_played(int kind);            /* how many times (tests) */
enum { SONG_SWEEP, SONG_WHISTLE, SONG_TRILL, SONG_COO, SONG_DRUM, SONG_LARK, SONG_CROAK, SONG_FEEBEE, NSONG };   /* the birds' songs */
#define SONG_WOOD (1 << SONG_SWEEP | 1 << SONG_WHISTLE | 1 << SONG_TRILL | 1 << SONG_DRUM | 1 << SONG_FEEBEE)   /* sung from a tree */
int  chorus_song(int x, int z, int i);     /* the place's i-th bird (0..2): its SONG_* */
int  chorus_rate(int x, int z);            /* the songs a minute there now (ALIVE.md step 2) */
float chorus_place(int x, int z);         /* the same at a usual hour: the land, season, plants, trees, weather (small.c: its birds seen) */
int  ambience_song(void);                  /* the last bird's song (tests) */
void sfx_song(int song, int semi, float x, float y, float z);   /* a bird of the place sings from there */
bool sfx_heron(float x, float y, float z, bool flushed);   /* a heron's croak from there (heard: within 16 blocks); flushed: it took off, else a call at dusk */
bool sfx_bat(float x, float y, float z, bool roost);       /* a bat's ticks and wing flutter from there, at night only; roost: near its roost, more of them */
void cave_ambience(int zone, int life, uint32_t frame);    /* every frame: the cave's own sounds for the dens.c zone (CZ_*) and cave_life you are in; it fades in under and out above */
float cave_level(void);                    /* how far under you are, 0 the surface .. 1 (tests) */
void ambience_reset(void);
int  ambience_mood(void);
void audio_test_chord(int vol);            /* six voices at once (tests) */
size_t audio_ram(void);

#endif /* LK_AUDIO_H */
