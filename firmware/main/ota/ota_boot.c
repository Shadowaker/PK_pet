#include "ota_boot.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"

static const char *TAG = "ota_boot";

#define TRIAL_MS 30000   /* running time before a new firmware counts as good (PLAN.md Phase 8b) */
#define RETRY_MS 10000

/* Set by app_main (ota_boot_init), read by the pet task (ota_boot_tick and the queries). */
static volatile bool s_on_trial;
static volatile bool s_new;              /* this start is the first run of an update */
static char s_bad_version[32];           /* an update that didn't confirm itself ("" = none) */
static int64_t s_next_try_us;

static const char *state_name(esp_ota_img_states_t s)
{
    switch (s) {
    case ESP_OTA_IMG_NEW:            return "new";
    case ESP_OTA_IMG_PENDING_VERIFY: return "on trial";
    case ESP_OTA_IMG_VALID:          return "confirmed";
    case ESP_OTA_IMG_INVALID:        return "invalid";
    case ESP_OTA_IMG_ABORTED:        return "aborted";
    case ESP_OTA_IMG_UNDEFINED:      return "undefined";
    }
    return "?";
}

void ota_boot_init(void)
{
    const esp_app_desc_t *app = esp_app_get_description();
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    /* After a USB flash (idf.py flash blanks otadata) the bootloader itself writes a VALID entry for
     * ota_0 on the first boot (set_actual_ota_seq, ESP-IDF bootloader_utility.c), so a USB-flashed
     * firmware shows "confirmed". Only a firmware installed over the air starts PENDING_VERIFY. */
    const bool has_state = esp_ota_get_state_partition(running, &st) == ESP_OK;
    ESP_LOGI(TAG, "firmware %s (built %s %s) in slot %s, %s", app->version, app->date, app->time,
             running->label, has_state ? state_name(st) : "no OTA state");

    const esp_partition_t *bad = esp_ota_get_last_invalid_partition();
    esp_app_desc_t bad_app;
    if (bad != NULL && esp_ota_get_partition_description(bad, &bad_app) == ESP_OK) {
        ESP_LOGW(TAG, "firmware %s in slot %s did not confirm itself: rolled back", bad_app.version, bad->label);
        strlcpy(s_bad_version, bad_app.version, sizeof(s_bad_version));
    }

    if (has_state && st == ESP_OTA_IMG_PENDING_VERIFY) {
        s_next_try_us = (int64_t)TRIAL_MS * 1000;
        s_on_trial = true;
        s_new = true;
        ESP_LOGI(TAG, "new firmware on trial: confirmed after %d s of running", TRIAL_MS / 1000);
    }
}

void ota_boot_tick(void)
{
    if (!s_on_trial) {
        return;
    }
    const int64_t now_us = esp_timer_get_time();
    if (now_us < s_next_try_us) {
        return;
    }
    const esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err == ESP_OK) {
        s_on_trial = false;
        ESP_LOGI(TAG, "firmware %s confirmed: it stays", esp_app_get_description()->version);
    } else {
        s_next_try_us = now_us + (int64_t)RETRY_MS * 1000;
        ESP_LOGE(TAG, "confirming the firmware failed (%s): retry in %d s", esp_err_to_name(err),
                 RETRY_MS / 1000);
    }
}

bool ota_boot_just_updated(void)
{
    return s_new;
}

const char *ota_boot_rolled_back(void)
{
    return s_bad_version;
}
