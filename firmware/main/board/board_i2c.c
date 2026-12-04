#include "board_i2c.h"
#include "board_pins.h"

#include "esp_log.h"

static const char *TAG = "board_i2c";

static i2c_master_bus_handle_t s_bus;

/* Devices we expect on the bus; addresses and sources are in board_pins.h. */
static const struct {
    uint8_t addr;
    const char *name;
} k_known[] = {
    { BOARD_TOUCH_I2C_ADDR,  "CST816S touch" },
    { BOARD_ES8311_I2C_ADDR, "ES8311 audio codec" },
    { BOARD_ES7210_I2C_ADDR, "ES7210 mic ADC" },
    { BOARD_IMU_I2C_ADDR,    "QMI8658 IMU" },
};

esp_err_t board_i2c_init(void)
{
    /* Same settings as Waveshare 01_factory/components/esp_bsp/bsp_i2c.c */
    const i2c_master_bus_config_t cfg = {
        .i2c_port = BOARD_I2C_PORT,
        .sda_io_num = BOARD_I2C_SDA,
        .scl_io_num = BOARD_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    esp_err_t err = i2c_new_master_bus(&cfg, &s_bus);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "bus ready: SDA=%d SCL=%d", BOARD_I2C_SDA, BOARD_I2C_SCL);
    }
    return err;
}

i2c_master_bus_handle_t board_i2c_bus(void)
{
    return s_bus;
}

static const char *known_name(uint8_t addr)
{
    for (size_t i = 0; i < sizeof(k_known) / sizeof(k_known[0]); i++) {
        if (k_known[i].addr == addr) {
            return k_known[i].name;
        }
    }
    return "unknown";
}

int board_i2c_scan(void)
{
    if (s_bus == NULL) {
        ESP_LOGE(TAG, "scan before init");
        return 0;
    }
    int found = 0;
    bool seen[sizeof(k_known) / sizeof(k_known[0])] = { 0 };

    for (uint8_t addr = 0x08; addr < 0x78; addr++) {
        if (i2c_master_probe(s_bus, addr, 50) == ESP_OK) {
            ESP_LOGI(TAG, "found 0x%02X  %s", addr, known_name(addr));
            for (size_t i = 0; i < sizeof(k_known) / sizeof(k_known[0]); i++) {
                if (k_known[i].addr == addr) {
                    seen[i] = true;
                }
            }
            found++;
        }
    }
    for (size_t i = 0; i < sizeof(k_known) / sizeof(k_known[0]); i++) {
        if (!seen[i]) {
            ESP_LOGW(TAG, "missing 0x%02X  %s", k_known[i].addr, k_known[i].name);
        }
    }
    ESP_LOGI(TAG, "scan done: %d device(s)", found);
    return found;
}
