#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Settings screen over the face (pure LVGL; LVGL task or under the lock).
 * Wi-Fi status + setup, clock, volume, brightness, reset pet (with confirmation). */

typedef enum {
    UI_SET_CLOSE,
    UI_SET_WIFI_SETUP,      /* "Set up" pressed */
    UI_SET_WIFI_CANCEL,     /* leave setup mode */
    UI_SET_VOLUME,          /* value = 0..100 */
    UI_SET_BRIGHTNESS,      /* value = 10..100 */
    UI_SET_RESET_PET,       /* confirmed */
} ui_settings_action_t;

typedef void (*ui_settings_cb_t)(ui_settings_action_t action, int value);

typedef struct {
    const char *wifi;       /* e.g. "Connected: HomeNet" */
    const char *clock;      /* e.g. "14:32  Central Europe" or "not set" */
    int volume;             /* 0..100 */
    int brightness;         /* 10..100 */
    bool setup_mode;        /* show the setup instructions instead of the settings */
    const char *setup_ssid; /* network to join in setup mode */
    const char *setup_ip;
} ui_settings_data_t;

void ui_settings_create(ui_settings_cb_t cb);
void ui_settings_show(const ui_settings_data_t *d);   /* also refreshes while open */
void ui_settings_hide(void);
bool ui_settings_is_open(void);
