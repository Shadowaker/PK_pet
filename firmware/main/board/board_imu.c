#include "board_imu.h"
#include "board_i2c.h"
#include "board_pins.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "qmi8658.h"

static const char *TAG = "board_imu";

static qmi8658_dev_t s_dev;
static bool s_ready;

esp_err_t board_imu_init(void)
{
    if (board_i2c_bus() == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    /* Init + ranges as in Waveshare ESP-IDF-5.5.1/03_qmi8658_example/main/main.c:36-45;
     * output rate lowered from 1000 Hz to 125 Hz (enough for a pet, less I2C traffic). */
    esp_err_t err = qmi8658_init(&s_dev, board_i2c_bus(), BOARD_IMU_I2C_ADDR);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "QMI8658 init failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_ERROR_CHECK(qmi8658_set_accel_range(&s_dev, QMI8658_ACCEL_RANGE_8G));
    ESP_ERROR_CHECK(qmi8658_set_accel_odr(&s_dev, QMI8658_ACCEL_ODR_125HZ));
    ESP_ERROR_CHECK(qmi8658_set_gyro_range(&s_dev, QMI8658_GYRO_RANGE_512DPS));
    ESP_ERROR_CHECK(qmi8658_set_gyro_odr(&s_dev, QMI8658_GYRO_ODR_125HZ));
    qmi8658_set_accel_unit_mg(&s_dev, true);
    qmi8658_set_gyro_unit_dps(&s_dev, true);

    /* Interrupt line: input only for now. No pull: the schematic net IMU_INT is driven by the chip. */
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << BOARD_IMU_INT,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&io));

    /* The first read right after configuration returns saturated values (seen on the board,
     * 2026-12-04): wait for a few samples at 125 Hz and throw one away. */
    vTaskDelay(pdMS_TO_TICKS(50));
    qmi8658_data_t discard;
    (void)qmi8658_read_sensor_data(&s_dev, &discard);

    s_ready = true;
    ESP_LOGI(TAG, "QMI8658 ready at 0x%02X (8 g, 512 dps, 125 Hz), INT line GPIO%d", BOARD_IMU_I2C_ADDR,
             BOARD_IMU_INT);
    return ESP_OK;
}

esp_err_t board_imu_read(board_imu_sample_t *out)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    qmi8658_data_t d;
    esp_err_t err = qmi8658_read_sensor_data(&s_dev, &d);
    if (err != ESP_OK) {
        return err;
    }
    out->ax = d.accelX / 1000.0f; /* mg -> g */
    out->ay = d.accelY / 1000.0f;
    out->az = d.accelZ / 1000.0f;
    out->gx = d.gyroX;
    out->gy = d.gyroY;
    out->gz = d.gyroZ;
    out->temp_c = d.temperature;
    return ESP_OK;
}

int board_imu_int_level(void)
{
    return gpio_get_level(BOARD_IMU_INT);
}
