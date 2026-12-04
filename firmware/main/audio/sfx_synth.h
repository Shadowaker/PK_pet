#pragma once

/* Procedural sound effects: pure C (host tests + WAV export in tests/pet_host).
 * Every sound is a short list of segments (pitch glide, waveform, vibrato, noise) rendered to
 * 16 kHz mono 16-bit PCM with a smooth envelope. Peak level stays below half scale so the
 * output volume control has headroom. */

#include <stddef.h>
#include <stdint.h>

#define SFX_RATE 16000

typedef enum {
    SFX_CHIRP,
    SFX_GIGGLE,
    SFX_EAT,
    SFX_BURP,
    SFX_YAWN,
    SFX_SNORE,
    SFX_WHINE,
    SFX_ALERT,       /* "I'm hungry!" / attention call */
    SFX_HAPPY,
    SFX_ANGRY,
    SFX_SURPRISED,
    SFX_HATCH,
    SFX_CLICK,
    SFX_CATCH,
    SFX_OUCH,
    SFX_COUNT,
} sfx_id_t;

/* Length of a sound in samples. */
size_t sfx_length(sfx_id_t id);

/* Render the whole sound into `out` (sfx_length(id) samples). */
void sfx_render(sfx_id_t id, int16_t *out);

const char *sfx_name(sfx_id_t id);
