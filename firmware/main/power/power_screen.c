#include "power_screen.h"
#include "board_display.h"

#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "power_screen";

static TaskHandle_t s_task;
static volatile bool s_on = true;
static uint8_t s_brightness;

static void screen_off(void)
{
    board_display_set_brightness(0);
    lvgl_port_stop(); /* freeze LVGL's clock: no animation, no rendering, no touch reads */
    if (lvgl_port_lock(0)) {
        /* Under the lock so no flush is started while the panel goes to sleep. */
        esp_lcd_panel_disp_on_off(board_display_panel(), false);
        esp_lcd_panel_disp_sleep(board_display_panel(), true);
        lvgl_port_unlock();
    }
    s_on = false;
    ESP_LOGI(TAG, "screen off");
}

static void screen_on(void)
{
    if (lvgl_port_lock(0)) {
        esp_lcd_panel_disp_sleep(board_display_panel(), false); /* driver waits 100 ms */
        esp_lcd_panel_disp_on_off(board_display_panel(), true);
        lv_obj_invalidate(lv_screen_active()); /* panel RAM may be stale after sleep */
        lvgl_port_unlock();
    }
    lvgl_port_resume();
    /* Let the first frame reach the panel before the backlight comes on (no flash of old pixels). */
    vTaskDelay(pdMS_TO_TICKS(60));
    board_display_set_brightness(s_brightness);
    s_on = true;
    ESP_LOGI(TAG, "screen on");
}

static void screen_task(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (s_on) {
            screen_off();
        } else {
            screen_on();
        }
    }
}

esp_err_t power_screen_init(uint8_t brightness_percent)
{
    s_brightness = brightness_percent;
    /* Core 0 with the UI; low priority, it only reacts to the button. */
    if (xTaskCreatePinnedToCore(screen_task, "screen", 3072, NULL, 3, &s_task, 0) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return board_display_set_brightness(brightness_percent);
}

void power_screen_toggle(void)
{
    if (s_task != NULL) {
        xTaskNotifyGive(s_task);
    }
}

bool power_screen_is_on(void)
{
    return s_on;
}
