#include "input_motion.h"
#include "board_imu.h"
#include "motion_store.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "input_motion";

/* Low power uses the IMU's wake-on-motion mode (low-power accel, gyro off). Its interrupt is not
 * a wake source any more (picking up doesn't light the screen): the threshold doesn't matter. */
#define WOM_THRESHOLD_MG 100

static motion_cal_t s_cal;
static input_motion_cb_t s_cb;
static volatile float s_tilt_x;   /* 32-bit store: atomic on the ESP32-S3 */
static bool s_running;
static motion_det_t s_det;
static SemaphoreHandle_t s_lock;  /* IMU access and s_det: motion task vs. pet task */
static TaskHandle_t s_task;
static volatile bool s_low_power;

/* Under s_lock. Returns the detector's event (MOTION_NONE if no sample). */
static motion_event_t sample_and_feed(void)
{
    board_imu_sample_t s;
    if (board_imu_read(&s) != ESP_OK) {
        return MOTION_NONE;
    }
    const float a_raw[3] = { s.ax, s.ay, s.az }, g_raw[3] = { s.gx, s.gy, s.gz };
    float a[3], g[3];
    motion_cal_accel_to_screen(&s_cal, a_raw, a);
    if (s_low_power) {
        g[0] = g[1] = g[2] = 0.0f;   /* gyro off: don't apply its offset either */
    } else {
        motion_cal_gyro_to_screen(&s_cal, g_raw, g);
    }
    s_tilt_x = a[0];
    return motion_feed(&s_det, a, g, (uint32_t)(esp_timer_get_time() / 1000));
}

static void deliver(motion_event_t e)
{
    if (e != MOTION_NONE) {
        ESP_LOGI(TAG, "%s", motion_event_name(e));
        if (s_cb != NULL) {
            s_cb(e);
        }
    }
}

static void motion_task(void *arg)
{
    (void)arg;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        if (s_low_power) {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);   /* until input_motion_set_low_power(false) */
            wake = xTaskGetTickCount();
            continue;
        }
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(1000 / MOTION_RATE_HZ));
        motion_event_t e = MOTION_NONE;
        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (!s_low_power) {
            e = sample_and_feed();
        }
        xSemaphoreGive(s_lock);
        deliver(e);   /* outside the lock: the callback may post to other tasks */
    }
}

esp_err_t input_motion_start(input_motion_cb_t cb)
{
    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }
    if (!motion_store_load(&s_cal)) {
        ESP_LOGW(TAG, "no motion calibration: motion events off");
        return ESP_ERR_NOT_FOUND;
    }
    s_cb = cb;
    motion_init(&s_det);
    s_running = true;
    /* Core 1 with the pet task; core 0 stays with the UI (PLAN.md architecture rules). */
    return xTaskCreatePinnedToCore(motion_task, "motion", 4096, NULL, 3, &s_task, 1) == pdPASS ? ESP_OK
                                                                                                : ESP_ERR_NO_MEM;
}

esp_err_t input_motion_set_low_power(bool on)
{
    if (s_lock == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = ESP_OK;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (on && !s_low_power) {
        err = board_imu_wom_enable(WOM_THRESHOLD_MG);
        s_low_power = err == ESP_OK;
    } else if (!on && s_low_power) {
        err = board_imu_wom_disable();
        s_low_power = false;
    }
    xSemaphoreGive(s_lock);
    if (!on && s_task != NULL) {
        xTaskNotifyGive(s_task);
    }
    return err;
}

bool input_motion_low_power(void)
{
    return s_low_power;
}

void input_motion_poll(void)
{
    if (!s_running || !s_low_power) {
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const motion_event_t e = s_low_power ? sample_and_feed() : MOTION_NONE;
    xSemaphoreGive(s_lock);
    deliver(e);
}

bool input_motion_available(void)
{
    return s_running;
}

float input_motion_tilt_x(void)
{
    return s_tilt_x;
}
