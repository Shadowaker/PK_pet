#include "sfx_synth.h"

#include <math.h>
#include <stdbool.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef enum { W_SINE, W_TRI, W_SOFTSQ, W_NOISE } wave_t;

/* One segment: glide f0 -> f1 over dur_ms, then silence gap_ms. */
typedef struct {
    float f0, f1;
    uint16_t dur_ms;
    uint8_t wave;
    float vol;          /* 0..1 */
    float vib_hz, vib_depth_hz;
    float noise;        /* 0..1 mix of low-passed noise */
    uint16_t gap_ms;
} seg_t;

#define END { 0, 0, 0, 0, 0, 0, 0, 0, 0 }

static const seg_t k_chirp[] = {
    { 1000, 1900, 70, W_SINE, 0.8f, 0, 0, 0, 40 },
    { 1200, 2200, 60, W_SINE, 0.7f, 0, 0, 0, 0 }, END };
static const seg_t k_giggle[] = {
    { 700, 950, 55, W_TRI, 0.7f, 30, 40, 0, 35 },
    { 720, 980, 55, W_TRI, 0.7f, 30, 40, 0, 35 },
    { 740, 1000, 55, W_TRI, 0.7f, 30, 40, 0, 35 },
    { 900, 600, 90, W_TRI, 0.6f, 30, 40, 0, 0 }, END };
static const seg_t k_eat[] = {
    { 320, 240, 70, W_SOFTSQ, 0.55f, 0, 0, 0.3f, 60 },
    { 330, 240, 70, W_SOFTSQ, 0.55f, 0, 0, 0.3f, 60 },
    { 340, 230, 80, W_SOFTSQ, 0.55f, 0, 0, 0.3f, 0 }, END };
static const seg_t k_burp[] = {
    { 140, 95, 380, W_SOFTSQ, 0.85f, 25, 15, 0.35f, 0 }, END };
static const seg_t k_yawn[] = {
    { 420, 620, 300, W_TRI, 0.55f, 0, 0, 0, 0 },
    { 620, 260, 700, W_TRI, 0.55f, 5, 20, 0.05f, 0 }, END };
static const seg_t k_snore[] = {
    { 90, 80, 900, W_NOISE, 0.6f, 0, 0, 0.7f, 300 },
    { 120, 140, 500, W_NOISE, 0.3f, 0, 0, 0.8f, 0 }, END };
static const seg_t k_whine[] = {
    { 760, 520, 650, W_SINE, 0.6f, 7, 25, 0, 0 }, END };
static const seg_t k_alert[] = {
    { 880, 880, 140, W_TRI, 0.7f, 0, 0, 0, 60 },
    { 660, 660, 200, W_TRI, 0.7f, 0, 0, 0, 160 },
    { 880, 880, 140, W_TRI, 0.7f, 0, 0, 0, 60 },
    { 660, 660, 220, W_TRI, 0.7f, 6, 15, 0, 0 }, END };
static const seg_t k_happy[] = {
    { 523, 523, 90, W_TRI, 0.6f, 0, 0, 0, 10 },
    { 659, 659, 90, W_TRI, 0.6f, 0, 0, 0, 10 },
    { 784, 784, 90, W_TRI, 0.6f, 0, 0, 0, 10 },
    { 1047, 1047, 160, W_TRI, 0.6f, 6, 10, 0, 0 }, END };
static const seg_t k_angry[] = {
    { 200, 170, 260, W_SOFTSQ, 0.7f, 18, 20, 0.2f, 0 }, END };
static const seg_t k_surprised[] = {
    { 400, 1400, 180, W_SINE, 0.8f, 0, 0, 0, 0 }, END };
static const seg_t k_hatch[] = {
    { 1568, 1568, 60, W_SINE, 0.5f, 0, 0, 0, 30 },
    { 2093, 2093, 60, W_SINE, 0.5f, 0, 0, 0, 30 },
    { 2637, 2637, 80, W_SINE, 0.5f, 0, 0, 0, 80 },
    { 1000, 1900, 70, W_SINE, 0.7f, 0, 0, 0, 40 },
    { 1200, 2200, 60, W_SINE, 0.6f, 0, 0, 0, 0 }, END };
static const seg_t k_click[] = {
    { 1800, 1200, 25, W_SINE, 0.5f, 0, 0, 0, 0 }, END };
static const seg_t k_catch[] = {
    { 1200, 1600, 50, W_SINE, 0.6f, 0, 0, 0, 0 }, END };
static const seg_t k_ouch[] = {
    { 300, 200, 150, W_SOFTSQ, 0.6f, 0, 0, 0.15f, 0 }, END };

static const seg_t *const k_sounds[SFX_COUNT] = {
    [SFX_CHIRP] = k_chirp, [SFX_GIGGLE] = k_giggle, [SFX_EAT] = k_eat,       [SFX_BURP] = k_burp,
    [SFX_YAWN] = k_yawn,   [SFX_SNORE] = k_snore,   [SFX_WHINE] = k_whine,   [SFX_ALERT] = k_alert,
    [SFX_HAPPY] = k_happy, [SFX_ANGRY] = k_angry,   [SFX_SURPRISED] = k_surprised,
    [SFX_HATCH] = k_hatch, [SFX_CLICK] = k_click,   [SFX_CATCH] = k_catch,   [SFX_OUCH] = k_ouch,
};

#define PEAK       16000.0f   /* about half scale: headroom for the volume control */
#define ATTACK_MS  5.0f
#define RELEASE_MS 15.0f

static size_t ms_to_samples(float ms)
{
    return (size_t)(ms * SFX_RATE / 1000.0f);
}

size_t sfx_length(sfx_id_t id)
{
    if ((unsigned)id >= SFX_COUNT) {
        return 0;
    }
    size_t n = 0;
    for (const seg_t *s = k_sounds[id]; s->dur_ms != 0; s++) {
        n += ms_to_samples(s->dur_ms) + ms_to_samples(s->gap_ms);
    }
    return n;
}

static float wave(uint8_t w, float phase)
{
    const float x = phase - floorf(phase);   /* 0..1 */
    switch (w) {
    case W_TRI:
        return 4.0f * fabsf(x - 0.5f) - 1.0f;
    case W_SOFTSQ: {
        /* square-ish but soft: first three odd harmonics */
        const float a = 2.0f * (float)M_PI * x;
        return (sinf(a) + sinf(3.0f * a) / 3.0f + sinf(5.0f * a) / 5.0f) * 0.9f;
    }
    default:
        return sinf(2.0f * (float)M_PI * x);
    }
}

void sfx_render(sfx_id_t id, int16_t *out)
{
    if ((unsigned)id >= SFX_COUNT) {
        return;
    }
    uint32_t rng = 0x1234567u + (uint32_t)id;   /* noise is the same every time */
    float lp = 0.0f;
    size_t o = 0;
    for (const seg_t *s = k_sounds[id]; s->dur_ms != 0; s++) {
        const size_t n = ms_to_samples(s->dur_ms);
        const size_t att = ms_to_samples(ATTACK_MS), rel = ms_to_samples(RELEASE_MS);
        float phase = 0.0f;
        for (size_t i = 0; i < n; i++) {
            const float t = (float)i / (float)n;
            const float tsec = (float)i / SFX_RATE;
            float f = s->f0 + (s->f1 - s->f0) * t;
            if (s->vib_hz > 0.0f) {
                f += s->vib_depth_hz * sinf(2.0f * (float)M_PI * s->vib_hz * tsec);
            }
            phase += f / SFX_RATE;

            /* low-passed noise (one-pole), cutoff near the segment's pitch x 4 */
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            const float white = (float)(rng & 0xFFFF) / 32768.0f - 1.0f;
            const float k = fminf(1.0f, 2.0f * (float)M_PI * f * 4.0f / SFX_RATE);
            lp += k * (white - lp);

            float v;
            if (s->wave == W_NOISE) {
                /* breathy: noise shaped by a slow swell, with a little tone under it */
                v = lp * 2.5f * s->noise + wave(W_SOFTSQ, phase) * (1.0f - s->noise);
            } else {
                v = wave(s->wave, phase) * (1.0f - s->noise) + lp * 2.5f * s->noise;
            }

            float env = 1.0f;
            if (i < att) {
                env = (float)i / (float)att;
            } else if (i + rel > n) {
                env = (float)(n - i) / (float)rel;
            }
            if (s->wave == W_NOISE) {
                env *= sinf((float)M_PI * t);  /* snore: in-out swell */
            }
            float sample = v * env * s->vol * PEAK;
            if (sample > 32000.0f) {
                sample = 32000.0f;
            } else if (sample < -32000.0f) {
                sample = -32000.0f;
            }
            out[o++] = (int16_t)sample;
        }
        for (size_t i = 0; i < ms_to_samples(s->gap_ms); i++) {
            out[o++] = 0;
        }
    }
}

const char *sfx_name(sfx_id_t id)
{
    static const char *const names[SFX_COUNT] = { "chirp", "giggle", "eat", "burp", "yawn", "snore", "whine",
                                                  "alert", "happy", "angry", "surprised", "hatch", "click",
                                                  "catch", "ouch" };
    return (unsigned)id < SFX_COUNT ? names[id] : "?";
}
