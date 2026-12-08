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
static bool s_wom;

/* --- QMI8658C registers and values, from the QMI8658C datasheet Rev 0.6 (QMI8658C.pdf in the
 *     project root): CAL1_L/H 0x0B/0x0C (Table 29), STATUS1 0x2F with CmdDone bit 0 and WoM
 *     bit 2 (Table 24 + section 9.3), CTRL_CMD_WRITE_WOM_SETTING 0x08 (Table 30). */
#define REG_CAL1_L          0x0B
#define REG_CAL1_H          0x0C
#define STATUS1_CMD_DONE    0x01
#define CMD_WRITE_WOM       0x08
/* CAL1_H bits 7:6 = 00: WoM on INT1, initial level 0 (Table 33). The package pin table (section
 * 1.5) puts INT1 on pin 4, which the schematic wires to IMU_INT = GPIO6 (board_pins.h). */
#define WOM_INT1_INIT_LOW   0x00
#define WOM_BLANKING        4       /* accel samples ignored at start (CAL1_H bits 5:0) */
#define CTRL9_TIMEOUT_MS    100

/* 8 g, 512 dps, 125 Hz, accel + gyro on. Ranges as in Waveshare
 * ESP-IDF-5.5.1/03_qmi8658_example/main/main.c:36-45; output rate lowered from 1000 Hz to
 * 125 Hz (enough for a pet, less I2C traffic). */
static esp_err_t normal_config(void)
{
    esp_err_t err = qmi8658_set_accel_range(&s_dev, QMI8658_ACCEL_RANGE_8G);
    if (err == ESP_OK) {
        err = qmi8658_set_accel_odr(&s_dev, QMI8658_ACCEL_ODR_125HZ);
    }
    if (err == ESP_OK) {
        err = qmi8658_set_gyro_range(&s_dev, QMI8658_GYRO_RANGE_512DPS);
    }
    if (err == ESP_OK) {
        err = qmi8658_set_gyro_odr(&s_dev, QMI8658_GYRO_ODR_125HZ);
    }
    if (err == ESP_OK) {
        err = qmi8658_enable_sensors(&s_dev, QMI8658_ENABLE_ACCEL | QMI8658_ENABLE_GYRO);
    }
    return err;
}

/* The first read right after configuration returns saturated values (seen on the board,
 * 2026-12-04). Gyro turn-on is ~60 ms + 3/ODR (datasheet section 7.2): wait, throw one away. */
static void settle(void)
{
    vTaskDelay(pdMS_TO_TICKS(90));
    qmi8658_data_t discard;
    (void)qmi8658_read_sensor_data(&s_dev, &discard);
}

/* CTRL9 protocol (datasheet section 5.8, "WCtrl9"): the CAL registers are already loaded; write
 * the command, wait for CmdDone in STATUS1 (the chip also raises INT1), and reading STATUS1
 * acknowledges it (INT1 goes low again). *int1_seen: INT1 was high while waiting. */
static esp_err_t ctrl9_command(uint8_t cmd, bool *int1_seen)
{
    *int1_seen = false;
    esp_err_t err = qmi8658_write_register(&s_dev, QMI8658_CTRL9, cmd);
    for (int t = 0; err == ESP_OK && t < CTRL9_TIMEOUT_MS; t++) {
        vTaskDelay(pdMS_TO_TICKS(1));
        *int1_seen |= gpio_get_level(BOARD_IMU_INT) == 1;
        uint8_t st = 0;
        err = qmi8658_read_register(&s_dev, QMI8658_STATUS1, &st, 1);
        if (err == ESP_OK && (st & STATUS1_CMD_DONE)) {
            return ESP_OK;
        }
    }
    return err != ESP_OK ? err : ESP_ERR_TIMEOUT;
}

/* WoM threshold 0 = WoM off (Table 33). Sensors must be disabled first (sections 9.4, 9.6). */
static esp_err_t write_wom(uint8_t threshold_mg, uint8_t cal1_h, bool *int1_seen)
{
    esp_err_t err = qmi8658_write_register(&s_dev, REG_CAL1_L, threshold_mg);
    if (err == ESP_OK) {
        err = qmi8658_write_register(&s_dev, REG_CAL1_H, cal1_h);
    }
    if (err == ESP_OK) {
        err = ctrl9_command(CMD_WRITE_WOM, int1_seen);
    }
    return err;
}

esp_err_t board_imu_init(void)
{
    if (board_i2c_bus() == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    /* Interrupt line: input; used as a light-sleep wake source by power_sleep (no ISR).
     * No pull: the schematic net IMU_INT is driven by the chip. */
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << BOARD_IMU_INT,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&io));

    /* Init as in Waveshare ESP-IDF-5.5.1/03_qmi8658_example/main/main.c:36; then normal_config(). */
    esp_err_t err = qmi8658_init(&s_dev, board_i2c_bus(), BOARD_IMU_I2C_ADDR);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "QMI8658 init failed: %s", esp_err_to_name(err));
        return err;
    }
    /* The IMU keeps power across an ESP32 reset: it may still be in wake-on-motion mode from
     * before. Leave it (section 9.6) so INT1 is back to normal. */
    bool int1_seen;
    ESP_ERROR_CHECK(qmi8658_enable_sensors(&s_dev, QMI8658_DISABLE_ALL));
    err = write_wom(0, 0, &int1_seen);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "clearing wake-on-motion: %s", esp_err_to_name(err));
    }
    ESP_ERROR_CHECK(normal_config());
    qmi8658_set_accel_unit_mg(&s_dev, true);
    qmi8658_set_gyro_unit_dps(&s_dev, true);

    settle();

    s_ready = true;
    ESP_LOGI(TAG, "QMI8658 ready at 0x%02X (8 g, 512 dps, 125 Hz); INT1 handshake %s on GPIO%d",
             BOARD_IMU_I2C_ADDR, err == ESP_OK && int1_seen ? "seen" : "NOT seen", BOARD_IMU_INT);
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
    /* In WoM mode the gyro is off and its registers hold stale values. */
    out->gx = s_wom ? 0.0f : d.gyroX;
    out->gy = s_wom ? 0.0f : d.gyroY;
    out->gz = s_wom ? 0.0f : d.gyroZ;
    out->temp_c = d.temperature;
    return ESP_OK;
}

int board_imu_int_level(void)
{
    return gpio_get_level(BOARD_IMU_INT);
}

/* Datasheet section 9.4, Figure 10: disable sensors (CTRL7 = 0), set accel rate and scale
 * (CTRL2), threshold in CAL1_L and interrupt/blanking in CAL1_H, CTRL9 WoM command, then
 * enable the accelerometer (CTRL7 aEN). Low-power accel needs the gyro off (Table 24 note 13). */
esp_err_t board_imu_wom_enable(uint8_t threshold_mg)
{
    if (!s_ready || threshold_mg == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    bool int1_seen = false;
    esp_err_t err = qmi8658_enable_sensors(&s_dev, QMI8658_DISABLE_ALL);
    if (err == ESP_OK) {
        err = qmi8658_set_accel_odr(&s_dev, QMI8658_ACCEL_ODR_LOWPOWER_21HZ);   /* 8 g kept */
    }
    if (err == ESP_OK) {
        err = write_wom(threshold_mg, WOM_INT1_INIT_LOW | WOM_BLANKING, &int1_seen);
    }
    if (err == ESP_OK) {
        err = qmi8658_enable_sensors(&s_dev, QMI8658_ENABLE_ACCEL);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "wake-on-motion setup failed: %s", esp_err_to_name(err));
        (void)board_imu_wom_disable();
        return err;
    }
    s_wom = true;
    /* Logged once: the CTRL9 handshake pulses INT1, so this proves INT1 reaches GPIO6. */
    static bool s_logged;
    if (!s_logged) {
        s_logged = true;
        ESP_LOGI(TAG, "wake-on-motion on (%u mg); INT1 handshake %s on GPIO%d, line now %d", threshold_mg,
                 int1_seen ? "seen" : "NOT seen", BOARD_IMU_INT, gpio_get_level(BOARD_IMU_INT));
    }
    return ESP_OK;
}

/* Datasheet section 9.6: CTRL7 = 0, WoM threshold 0 + CTRL9 WoM command (interrupt pins back to
 * normal), then configure as after a reset. Reading STATUS1 in the handshake clears the WoM bit. */
esp_err_t board_imu_wom_disable(void)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    bool int1_seen;
    esp_err_t err = qmi8658_enable_sensors(&s_dev, QMI8658_DISABLE_ALL);
    if (err == ESP_OK) {
        err = write_wom(0, 0, &int1_seen);
    }
    s_wom = false;
    if (err == ESP_OK) {
        err = normal_config();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "leaving wake-on-motion failed: %s", esp_err_to_name(err));
        return err;
    }
    settle();
    return ESP_OK;
}

bool board_imu_wom_active(void)
{
    return s_wom;
}
