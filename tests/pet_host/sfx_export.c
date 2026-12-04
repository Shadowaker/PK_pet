/* Writes every sound effect as a WAV file, to listen to them on the PC:
 *   tests/pet_host/build/sfx_export <dir>      */
#include <stdio.h>
#include <stdlib.h>
#include "sfx_synth.h"

static void put16(FILE *f, unsigned v) { fputc(v & 0xFF, f); fputc((v >> 8) & 0xFF, f); }
static void put32(FILE *f, unsigned v) { put16(f, v & 0xFFFF); put16(f, v >> 16); }

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    for (int id = 0; id < SFX_COUNT; id++) {
        const size_t n = sfx_length((sfx_id_t)id);
        int16_t *buf = malloc(n * sizeof(int16_t));
        sfx_render((sfx_id_t)id, buf);
        char path[512];
        snprintf(path, sizeof(path), "%s/%02d_%s.wav", dir, id, sfx_name((sfx_id_t)id));
        FILE *f = fopen(path, "wb");
        if (f == NULL) {
            perror(path);
            return 1;
        }
        fwrite("RIFF", 1, 4, f); put32(f, (unsigned)(36 + n * 2)); fwrite("WAVEfmt ", 1, 8, f);
        put32(f, 16); put16(f, 1); put16(f, 1); put32(f, SFX_RATE); put32(f, SFX_RATE * 2); put16(f, 2); put16(f, 16);
        fwrite("data", 1, 4, f); put32(f, (unsigned)(n * 2));
        for (size_t i = 0; i < n; i++) {
            put16(f, (unsigned)(uint16_t)buf[i]);
        }
        fclose(f);
        free(buf);
        printf("%s  (%.2f s)\n", path, (double)n / SFX_RATE);
    }
    return 0;
}
