#include "audio_service.h"
#include "board_audio.h"

#include <stdlib.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs.h"

static const char *TAG = "audio";

#define QUEUE_LEN      6
/* The volume setting is scaled: 100 % = MAX_CODEC_VOL % of the codec volume; the default is
 * 44 % = 35 % codec volume (owner 2026-12-08; README "Power and battery"). */
#define MAX_CODEC_VOL  80
#define DEFAULT_VOLUME 44
#define IDLE_OFF_MS    2000  /* speaker (codec + amp) off after this long without sounds */
#define DMA_TAIL_MS    100   /* I2S DMA holds 6 x 240 frames = 90 ms at 16 kHz (board_audio.c) */

static QueueHandle_t s_queue;
static volatile int s_volume = DEFAULT_VOLUME;
static volatile bool s_alerts_only;
static volatile bool s_playing;
static volatile bool s_speaker_on;
static esp_pm_lock_handle_t s_pm_lock;

static void load_volume(void)
{
    nvs_handle_t h;
    if (nvs_open("audio", NVS_READONLY, &h) == ESP_OK) {
        int32_t v;
        if (nvs_get_i32(h, "vol2", &v) == ESP_OK && v >= 0 && v <= 100) {
            s_volume = (int)v;
        }
        nvs_close(h);
    }
}

static void audio_task(void *arg)
{
    (void)arg;
    for (;;) {
        sfx_id_t id;
        /* Peek first so audio_is_busy() never sees "queue empty, not playing" in between. */
        if (xQueuePeek(s_queue, &id, s_speaker_on ? pdMS_TO_TICKS(IDLE_OFF_MS) : portMAX_DELAY) != pdTRUE) {
            board_audio_speaker_power(false);   /* quiet for a while: codec + amp off */
            s_speaker_on = false;
            continue;
        }
        s_playing = true;
        if (!s_speaker_on) {
            s_speaker_on = board_audio_speaker_power(true) == ESP_OK;
        }
        (void)xQueueReceive(s_queue, &id, 0);
        esp_pm_lock_acquire(s_pm_lock);   /* render at full CPU speed: no delay before the sound */
        const size_t n = sfx_length(id);
        /* Up to 2 s of 16 kHz audio (64 kB): PSRAM is fine, the I2S driver copies it into DMA buffers. */
        int16_t *pcm = heap_caps_malloc(n * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (pcm == NULL) {
            ESP_LOGE(TAG, "no memory for %s", sfx_name(id));
            esp_pm_lock_release(s_pm_lock);
            s_playing = uxQueueMessagesWaiting(s_queue) > 0;
            continue;
        }
        sfx_render(id, pcm);
        board_audio_set_volume((s_volume * MAX_CODEC_VOL + 50) / 100);
        if (board_audio_write(pcm, n * sizeof(int16_t)) != ESP_OK) {
            ESP_LOGE(TAG, "play %s failed", sfx_name(id));
        }
        heap_caps_free(pcm);
        esp_pm_lock_release(s_pm_lock);
        if (uxQueueMessagesWaiting(s_queue) == 0) {
            vTaskDelay(pdMS_TO_TICKS(DMA_TAIL_MS));   /* the DMA buffers are still playing */
            s_playing = false;
        }
    }
}

esp_err_t audio_service_start(void)
{
    load_volume();
    ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "audio", &s_pm_lock));
    s_queue = xQueueCreate(QUEUE_LEN, sizeof(sfx_id_t));
    if (s_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }
    /* board_audio_init left both on: the speaker goes off after IDLE_OFF_MS, the mic now
     * (nothing records until voice, Phase 7; the hardware test doesn't start this service). */
    s_speaker_on = true;
    board_audio_mic_power(false);
    ESP_LOGI(TAG, "ready, volume %d%%", s_volume);
    /* Core 1: audio and network (PLAN.md architecture rules) */
    return xTaskCreatePinnedToCore(audio_task, "audio", 4096, NULL, 5, NULL, 1) == pdPASS ? ESP_OK
                                                                                         : ESP_ERR_NO_MEM;
}

void audio_play(sfx_id_t id)
{
    if (s_queue == NULL || s_volume == 0 || (unsigned)id >= SFX_COUNT) {
        return;
    }
    if (s_alerts_only && id != SFX_ALERT) {
        return;
    }
    if (xQueueSend(s_queue, &id, 0) != pdTRUE) {
        ESP_LOGD(TAG, "queue full, dropped %s", sfx_name(id));
    }
}

bool audio_is_busy(void)
{
    /* The speaker-off countdown runs on FreeRTOS ticks, which stop in light sleep: stay awake
     * until the speaker is off, or it would stay powered through the sleep. */
    return s_playing || s_speaker_on || (s_queue != NULL && uxQueueMessagesWaiting(s_queue) > 0);
}

void audio_set_alerts_only(bool alerts_only)
{
    s_alerts_only = alerts_only;
}

int audio_get_volume(void)
{
    return s_volume;
}

void audio_set_volume(int percent)
{
    s_volume = percent < 0 ? 0 : (percent > 100 ? 100 : percent);
    nvs_handle_t h;
    if (nvs_open("audio", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_i32(h, "vol2", s_volume);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "volume %d%%", s_volume);
}
