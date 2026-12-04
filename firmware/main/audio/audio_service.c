#include "audio_service.h"
#include "board_audio.h"

#include <stdlib.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs.h"

static const char *TAG = "audio";

#define QUEUE_LEN      6
#define DEFAULT_VOLUME 60

static QueueHandle_t s_queue;
static volatile int s_volume = DEFAULT_VOLUME;
static volatile bool s_alerts_only;

static void load_volume(void)
{
    nvs_handle_t h;
    if (nvs_open("audio", NVS_READONLY, &h) == ESP_OK) {
        int32_t v;
        if (nvs_get_i32(h, "vol", &v) == ESP_OK && v >= 0 && v <= 100) {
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
        if (xQueueReceive(s_queue, &id, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        const size_t n = sfx_length(id);
        /* Up to 2 s of 16 kHz audio (64 kB): PSRAM is fine, the I2S driver copies it into DMA buffers. */
        int16_t *pcm = heap_caps_malloc(n * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (pcm == NULL) {
            ESP_LOGE(TAG, "no memory for %s", sfx_name(id));
            continue;
        }
        sfx_render(id, pcm);
        board_audio_set_volume(s_volume);
        if (board_audio_write(pcm, n * sizeof(int16_t)) != ESP_OK) {
            ESP_LOGE(TAG, "play %s failed", sfx_name(id));
        }
        heap_caps_free(pcm);
    }
}

esp_err_t audio_service_start(void)
{
    load_volume();
    s_queue = xQueueCreate(QUEUE_LEN, sizeof(sfx_id_t));
    if (s_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }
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
        nvs_set_i32(h, "vol", s_volume);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "volume %d%%", s_volume);
}
