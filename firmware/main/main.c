/* Monster Pet — init order and task startup only. */
#include "esp_log.h"
#include "sdkconfig.h"

#include "board_audio.h"
#include "board_battery.h"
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
    ESP_ERROR_CHECK(board_touch_init());
    ESP_ERROR_CHECK(board_audio_init());
    ESP_ERROR_CHECK(board_imu_init());

#if CONFIG_PET_HW_TEST
    ESP_ERROR_CHECK(hw_test_run());
#else
    board_display_set_brightness(80);
    ESP_LOGW(TAG, "no pet UI yet (Phase 2); enable PET_HW_TEST for the test screen");
#endif
}
