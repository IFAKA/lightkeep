/*
 * words.h - what words.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_WORDS_H
#define LK_WORDS_H

/* ---------- names (words.c): ideas, and what the letter entry completes ---------- */
enum { WL_PET_IDEAS, WL_PETS, WL_PLACES, WL_WORLDS, NWL };
int  words_n(int list);
const char *words_at(int list, int i);     /* up to 8 letters, 0-terminated */
/* The alt-th word (by rank) longer than pre[0..n) that starts with it, for a name entry kind
   (E_PET_NAME, E_MARK_NAME, E_WORLD_NAME): copied to out (9), returns its length, 0 = none.
   *count (if given): how many there are. */
int  words_complete(int kind, const char *pre, int n, int alt, char *out, int *count);
int  words_rank(int kind, const char *pre, int n, const char *w);   /* w's alt among those, -1 = not one */
char words_next(char prev);                /* the likeliest letter after prev (anything else: the first letter) */

#endif /* LK_WORDS_H */
