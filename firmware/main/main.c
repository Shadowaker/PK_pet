/* Monster Pet — init order and task startup only. */
#include "esp_log.h"

#include "board_audio.h"
#include "board_battery.h"
#include "board_buttons.h"
#include "board_display.h"
#include "board_i2c.h"
#include "board_imu.h"
#include "board_touch.h"
#include "hw_test.h"

static const char *TAG = "main";

void app_main(void)
{
    ESP_LOGI(TAG, "Monster Pet booting");

    /* First: hold the battery power latch so the board stays on when running from battery. */
    ESP_ERROR_CHECK(board_battery_init());

    ESP_ERROR_CHECK(board_i2c_init());
    board_i2c_scan();

    ESP_ERROR_CHECK(board_display_init());
    if (hw_test_display() != ESP_OK) {
        ESP_LOGE(TAG, "display test failed");
    }

    ESP_ERROR_CHECK(board_touch_init());

    ESP_ERROR_CHECK(board_audio_init());
    hw_test_beep();
    if (hw_test_mic_meter_start() != ESP_OK) {
        ESP_LOGE(TAG, "mic meter not started");
    }

    ESP_ERROR_CHECK(board_imu_init());
    ESP_ERROR_CHECK(board_buttons_init(hw_test_on_button, NULL));
    if (hw_test_sensors_start() != ESP_OK) {
        ESP_LOGE(TAG, "sensor test not started");
    }

    hw_test_touch();
}
