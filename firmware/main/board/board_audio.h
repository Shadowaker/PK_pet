#pragma once

#include <stdbool.h>

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

/* ES8311 speaker codec + ES7210 mic ADC via esp_codec_dev, I2S0 full duplex.
 * Format both ways: 16 kHz, 16-bit signed, mono. Needs board_i2c_init() first. */
#define BOARD_AUDIO_SAMPLE_RATE 16000

/* with_mic: also set up the microphone path (I2S RX + ES7210); only the hardware test records
 * for now. Without it the ES7210 is put into standby and board_audio_read() fails. */
esp_err_t board_audio_init(bool with_mic);

/* Speaker volume 0..100. 0 also keeps the amplifier quiet. */
esp_err_t board_audio_set_volume(int percent);

/* Mic gain in dB (ES7210 PGA, 0..37.5). */
esp_err_t board_audio_set_mic_gain(float db);

/* Blocking write/read of 16-bit mono PCM. len is in bytes. */
/* Power: board_audio_init leaves the speaker on and the mic off. Off = codec suspended (ES8311 also mutes
 * and switches the NS4150B amp off via its PA pin), I2S direction stopped. On again restores
 * the same format; set the volume again after the speaker comes back. */
esp_err_t board_audio_speaker_power(bool on);
esp_err_t board_audio_mic_power(bool on);

esp_err_t board_audio_write(const int16_t *pcm, size_t len);
esp_err_t board_audio_read(int16_t *pcm, size_t len);
