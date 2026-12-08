#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "sfx_synth.h"

/* Plays sound effects one at a time from a small queue (task on core 1). Volume 0..100 is
 * kept in NVS ("audio"/"vol2"); 100 % = 80 % of the codec volume (README "Power and battery"). Needs board_audio_init() and nvs_flash_init(). */
esp_err_t audio_service_start(void);

/* Queue a sound; never blocks (dropped when the queue is full or the volume is 0). Any task. */
void audio_play(sfx_id_t id);

/* A sound is queued or still playing (including the I2S DMA tail). Any task. */
bool audio_is_busy(void);

/* Screen off: only warnings (SFX_ALERT) play, everything else is dropped. */
void audio_set_alerts_only(bool alerts_only);

int audio_get_volume(void);
void audio_set_volume(int percent);   /* saved to NVS */
