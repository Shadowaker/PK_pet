#include "motion_store.h"

#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "motion_cal";

bool motion_store_load(motion_cal_t *cal)
{
    nvs_handle_t h;
    if (nvs_open("motion", NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    size_t len = sizeof(*cal);
    const esp_err_t err = nvs_get_blob(h, "cal", cal, &len);
    nvs_close(h);
    return err == ESP_OK && len == sizeof(*cal) && cal->version == MOTION_CAL_VERSION;
}

esp_err_t motion_store_save(const motion_cal_t *cal)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open("motion", NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(h, "cal", cal, sizeof(*cal));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

void motion_store_log(const motion_cal_t *cal)
{
    static const char ax[] = { 'x', 'y', 'z' };
    ESP_LOGI(TAG, "screen X = %csensor_%c, Y = %csensor_%c, Z = %csensor_%c | gyro bias %.2f %.2f %.2f dps | g scale %.3f",
             cal->sign[0] > 0 ? '+' : '-', ax[cal->axis[0]], cal->sign[1] > 0 ? '+' : '-', ax[cal->axis[1]],
             cal->sign[2] > 0 ? '+' : '-', ax[cal->axis[2]], cal->gyro_bias[0], cal->gyro_bias[1], cal->gyro_bias[2],
             cal->g_scale);
}
