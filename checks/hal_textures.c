/*
 * hal_textures.c - the grown 16x16 tiles with their growth steps, for the explainer site (LK_DEV only; `build/textures OUT.json`).
 *
 * Each tile is grown by grow.c's own process alone (tex_init, then that tile's grow function stopped after N steps: grow_dev_run), and read back
 * from the tile table as RGB. The last step of each is checked equal to the tile the game itself grows. Colours are the grown palette before a
 * land's look is applied (grass and leaves are tinted by the place's warmth in the game).
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"
#include "../games/lightkeep/render_int.h"

#ifndef LK_DEV
#error "hal_textures.c needs an LK_DEV build"
#endif
uint32_t hal_time_us(void) { return 0; }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

typedef struct { uint8_t c[768]; } tile_t;
static void read_tile(const grow_dev_t *g, tile_t *t)
{
    const uint8_t *ix = &tex[g->row][0][0][0];
    const uint16_t *pal = &tex_pal[tex_off[g->blk - 1]];
    for (int i = 0; i < 256; i++) {
        uint16_t c = pal[ix[i]];
        t->c[i * 3] = (uint8_t)((c >> 11) * 255 / 31); t->c[i * 3 + 1] = (uint8_t)(((c >> 5) & 63) * 255 / 63); t->c[i * 3 + 2] = (uint8_t)((c & 31) * 255 / 31);
    }
}
static void put_tile(FILE *f, const tile_t *t)
{
    fputc('[', f);
    for (int i = 0; i < 768; i++) fprintf(f, "%s%d", i ? "," : "", t->c[i]);
    fputc(']', f);
}
static const char *about(const char *n)
{
    if (!strcmp(n, "grass")) return "tussocks on a jittered grid, each its own vigour; blades lean together; soil shows between; then light and shade; then the season's details (summer here)";
    if (!strcmp(n, "dirt")) return "a mottle of humus and mineral, grains in clusters, then pebbles thrown in one by one, none nearer than 4.5 texels, each lit on top with a shadow under it";
    if (!strcmp(n, "stone")) return "rock laid in beds 3-6 texels thick, each its own tone; grain; bedding planes weathered back in runs; joints across the beds, staggered, dark with a lit lip and a shadow side";
    if (!strcmp(n, "sand")) return "wind ripples grown by a transport model (Nishimori and Ouchi): each step every site hops grains downwind a length that grows with its height, then creeps toward its neighbours; lit by slope, dark grains in the troughs";
    if (!strcmp(n, "gravel")) return "stones thrown one by one as a Poisson disc, each its own rock, lit upper left; the gaps between them dark";
    if (!strcmp(n, "leaves")) return "leaves thrown one by one (Poisson disc), each its own shade of the season's green, lit on its upper left; between them the crown's dark inside";
    if (!strcmp(n, "bark")) return "a cellular automaton up the trunk row by row: fissures go on, wander, close, and open where a plate is widest; fibres on the plates, a lit lip (rows not grown yet are plain bark colour)";
    return "a ring a year: pale spring wood then a dark band of summer wood, good years wide and droughts narrow, the pith off the middle, bark round it, a drying crack";
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "textures.json";
    FILE *f = fopen(path, "w");
    if (!f) { perror(path); return 1; }
    fprintf(f, "{\n \"tile_size\": 16, \"encoding\": \"rgb: 768 numbers, row-major, texel i = (y*16+x), r,g,b 0-255\",\n \"tiles\": [\n");
    int first = 1, bad = 0;
    for (const grow_dev_t *g = grow_dev; g->name; g++) {
        tex_init();
        tile_t whole; read_tile(g, &whole);
        int samples[64], ns = 0;
        if (g->max < 0) samples[ns++] = -1;
        else if (g->max <= 17) for (int k = 0; k <= g->max; k++) samples[ns++] = k;
        else if (g->max == 200) { static const int s200[] = {0, 1, 2, 4, 7, 12, 20, 35, 60, 100, 150, 200}; for (unsigned k = 0; k < sizeof s200 / sizeof s200[0]; k++) samples[ns++] = s200[k]; }
        else for (int k = 0; k <= g->max && ns < 63; k += g->max / 10) samples[ns++] = k;
        if (g->max > 0 && samples[ns - 1] != g->max) samples[ns++] = g->max;
        fprintf(f, "%s  {\"name\": \"%s\", \"block\": %d, \"unit\": \"%s\", \"process\": \"%s\",\n   \"steps\": [", first ? "" : ",\n", g->name, g->blk, g->unit, about(g->name));
        first = 0;
        tile_t prev; int have = 0, wrote = 0;
        for (int k = 0; k < ns; k++) {
            tex_init();
            grow_dev_run(g, samples[k]);
            tile_t t; read_tile(g, &t);
            if (k == ns - 1 && memcmp(&t, &whole, sizeof t)) { printf("textures: %s: the last step differs from the game's own tile\n", g->name); bad++; }
            if (have && !memcmp(&prev, &t, sizeof t) && k != ns - 1) continue;   /* (a step that changed nothing is not repeated) */
            fprintf(f, "%s{\"step\": %d, \"rgb\": ", wrote ? ",\n    " : "\n    ", samples[k] < 0 ? 0 : samples[k]);
            put_tile(f, &t); fputc('}', f);
            prev = t; have = 1; wrote++;
        }
        fprintf(f, "],\n   \"final\": "); put_tile(f, &whole); fputc('}', f);
        printf("textures: %-8s %d steps\n", g->name, wrote);
    }
    fprintf(f, "\n ],\n \"notes\": \"Real engine output (games/lightkeep/grow.c): each tile is grown by its own process, stopped after N steps (a LK_DEV-only limit, grow_lim; the shipping build and the normal path run the whole process). The last step of each equals the tile the game grows (checked). Colours are the grown palette before a land's look is applied (the game tints grass and leaves by the place's warmth and the season; summer here). Steps that changed nothing are left out. The log's end (log_end) is one step: its rings are laid in one pass.\"\n}\n");
    fclose(f);
    return bad != 0;
}
