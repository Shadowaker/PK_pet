/* Monster Pet — init order and task startup only. */
#include "esp_log.h"

#include "board_i2c.h"

static const char *TAG = "main";

void app_main(void)
{
    ESP_LOGI(TAG, "Monster Pet booting");

    ESP_ERROR_CHECK(board_i2c_init());
    board_i2c_scan();
}
