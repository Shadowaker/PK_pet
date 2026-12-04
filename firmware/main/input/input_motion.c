#include "input_motion.h"
#include "board_imu.h"
#include "motion_store.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "input_motion";

static motion_cal_t s_cal;
static input_motion_cb_t s_cb;
static volatile float s_tilt_x;   /* 32-bit store: atomic on the ESP32-S3 */
static bool s_running;

static void motion_task(void *arg)
{
    (void)arg;
    motion_det_t det;
    motion_init(&det);
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(1000 / MOTION_RATE_HZ));
        board_imu_sample_t s;
        if (board_imu_read(&s) != ESP_OK) {
            continue;
        }
        const float a_raw[3] = { s.ax, s.ay, s.az }, g_raw[3] = { s.gx, s.gy, s.gz };
        float a[3], g[3];
        motion_cal_accel_to_screen(&s_cal, a_raw, a);
        motion_cal_gyro_to_screen(&s_cal, g_raw, g);
        s_tilt_x = a[0];
        const motion_event_t e = motion_feed(&det, a, g, (uint32_t)(esp_timer_get_time() / 1000));
        if (e != MOTION_NONE) {
            ESP_LOGI(TAG, "%s", motion_event_name(e));
            if (s_cb != NULL) {
                s_cb(e);
            }
        }
    }
}

esp_err_t input_motion_start(input_motion_cb_t cb)
{
    if (!motion_store_load(&s_cal)) {
        ESP_LOGW(TAG, "no motion calibration: motion events off");
        return ESP_ERR_NOT_FOUND;
    }
    s_cb = cb;
    s_running = true;
    /* Core 1 with the pet task; core 0 stays with the UI (PLAN.md architecture rules). */
    return xTaskCreatePinnedToCore(motion_task, "motion", 4096, NULL, 3, NULL, 1) == pdPASS ? ESP_OK
                                                                                             : ESP_ERR_NO_MEM;
}

bool input_motion_available(void)
{
    return s_running;
}

float input_motion_tilt_x(void)
{
    return s_tilt_x;
}
