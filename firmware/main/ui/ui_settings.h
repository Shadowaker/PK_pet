#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Settings over the face (pure LVGL; LVGL task or under the lock). Three pages, swipe left/right:
 *   1 Wi-Fi & Time  2 Sound & Screen  3 Pet
 * Swipe down closes it (PLUS/BOOT are handled by the caller). */

typedef enum {
    UI_SET_CLOSE,           /* swiped down */
    UI_SET_WIFI_SETUP,      /* "Set up Wi-Fi" pressed */
    UI_SET_WIFI_CANCEL,     /* leave setup mode */
    UI_SET_WIFI_SYNC,       /* "Sync now" pressed */
    UI_SET_VOLUME,          /* value = 0..100 */
    UI_SET_BRIGHTNESS,      /* value = 10..100 */
    UI_SET_RESET_PET,       /* confirmed */
    UI_SET_TZ_PREV,         /* time zone < */
    UI_SET_TZ_NEXT,         /* time zone > */
} ui_settings_action_t;

typedef void (*ui_settings_cb_t)(ui_settings_action_t action, int value);

typedef struct {
    const char *wifi;       /* e.g. "Connected: HomeNet" */
    const char *clock;      /* "14:32", or "--:--" when not set */
    const char *date;       /* "Thu 4 Dec", or a hint when not set */
    const char *zone;       /* time zone name */
    int volume;             /* 0..100 */
    int brightness;         /* 10..100 */
    bool setup_mode;        /* show the Wi-Fi setup instructions instead of the pages */
    const char *setup_ssid; /* network to join in setup mode */
    const char *setup_ip;
} ui_settings_data_t;

void ui_settings_create(ui_settings_cb_t cb);
void ui_settings_show(const ui_settings_data_t *d);   /* also refreshes while open */
void ui_settings_hide(void);
bool ui_settings_is_open(void);
void ui_settings_set_page(int page);                  /* 0..2, without animation */
