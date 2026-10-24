/*
 * hal_sfxdump.c - the game's own UI sounds written as WAV files, for the public page (web/DATA.md "Audio").
 * Each is the real sfx() of audio.c, run through game_audio() with the dice fixed, mono, 22,050 Hz
 * (the Pico's rate). Trailing silence is cut, a 10 ms fade ends each file.
 *
 * usage: build/sfxdump DIR   (writes DIR/click.wav select.wav place.wav torch.wav no.wav success.wav; hal/sfx_dump.sh encodes them)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

uint32_t hal_time_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u);
}
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static int16_t buf[AUDIO_HZ];

static void wav(const char *path, const int16_t *s, int n)
{
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    uint32_t data = (uint32_t)n * 2, riff = 36 + data, sr = AUDIO_HZ, br = AUDIO_HZ * 2, fmt = 16;
    uint16_t pcm = 1, ch = 1, align = 2, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fmt, 4, 1, f); fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&sr, 4, 1, f);
    fwrite(&br, 4, 1, f); fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f); fwrite(s, 2, (size_t)n, f);
    fclose(f);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    static const struct { const char *name; int id; } list[] = {
        {"click", SFX_CLICK}, {"select", SFX_OK}, {"place", SFX_PLACE}, {"torch", SFX_LIGHT}, {"no", SFX_NO}, {"success", SFX_PICKUP},
    };
    runner_init();
    S.sound = 1; S.music = 0;
    in_world = true; scr = SC_PLAY;
    for (unsigned i = 0; i < sizeof list / sizeof *list; i++) {
        audio_init(); audio_space(0); audio_dice(1234);
        sfx(list[i].id);
        memset(buf, 0, sizeof buf);
        game_audio(buf, AUDIO_HZ * 6 / 10);
        int n = AUDIO_HZ * 6 / 10;
        while (n > 0 && abs(buf[n - 1]) < 8) n--;
        int fade = AUDIO_HZ / 100;
        for (int k = 0; k < fade && k < n; k++) buf[n - 1 - k] = (int16_t)(buf[n - 1 - k] * k / fade);
        char p[512];
        snprintf(p, sizeof p, "%s/%s.wav", dir, list[i].name);
        wav(p, buf, n);
        printf("%-8s %5d samples %4d ms\n", list[i].name, n, n * 1000 / AUDIO_HZ);
    }
    return 0;
}
