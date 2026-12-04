/* Monster Pet — init order and task startup only. */
#include "esp_log.h"

#include "board_audio.h"
#include "board_display.h"
#include "board_i2c.h"
#include "board_touch.h"
#include "hw_test.h"

static const char *TAG = "main";

void app_main(void)
{
    ESP_LOGI(TAG, "Monster Pet booting");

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

    hw_test_touch();
}
