/* Monster Pet — init order and task startup only. */
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_random.h"
#include "nvs_flash.h"
#include "esp_lvgl_port.h"
#include "sdkconfig.h"

#include "audio_service.h"
#include "board_audio.h"
#include "board_battery.h"
#include "board_buttons.h"
#include "board_display.h"
#include "board_i2c.h"
#include "board_imu.h"
#include "board_pins.h"
#include "board_touch.h"
#include "game_service.h"
#include "hw_test.h"
#include "input_motion.h"
#include "input_touch.h"
#include "net_time.h"
#include "net_wifi.h"
#include "net_ota.h"
#include "motion_cal_run.h"
#include "ota_boot.h"
#include "motion_store.h"
#include "pet_service.h"
#include "power_screen.h"
#include "power_sleep.h"
#include "ui_face.h"
#include "ui_lvgl.h"

static const char *TAG = "main";


/* Buttons (button timer task: keep short, never block):
 *   PWR click: screen off/on      PLUS click: open/close the menu      BOOT click: back (close)
 *   PLUS double-click: stats
 *   PLUS + BOOT held together: new egg.   PLUS/BOOT are ignored while the screen is off. */
static void on_button(board_btn_id_t id, board_btn_event_t ev, void *ctx)
{
    (void)ctx;
    if (id == BOARD_BTN_ID_PWR) {
        if (ev == BOARD_BTN_EV_CLICK) {
            pet_service_post(PET_EV_BTN_PWR); /* the pet service animates and switches */
        }
        return;
    }
    if (!power_screen_is_on()) {
        if (ev == BOARD_BTN_EV_CLICK || ev == BOARD_BTN_EV_DOUBLE_CLICK) {
            pet_service_post(PET_EV_ACTIVITY);   /* wakes the screen if it went off by itself */
        }
        return;
    }
    if (game_service_is_running()) {
        return;
    }
    static bool held[BOARD_BTN_ID_COUNT];
    if (ev == BOARD_BTN_EV_DOWN || ev == BOARD_BTN_EV_UP) {
        held[id] = ev == BOARD_BTN_EV_DOWN;
        return;
    }
    if (ev == BOARD_BTN_EV_LONG_PRESS && held[BOARD_BTN_ID_PLUS] && held[BOARD_BTN_ID_BOOT]) {
        pet_service_post(PET_EV_NEW_EGG);
    } else if (id == BOARD_BTN_ID_PLUS && ev == BOARD_BTN_EV_CLICK) {
        pet_service_post(PET_EV_BTN_PLUS);
    } else if (id == BOARD_BTN_ID_PLUS && ev == BOARD_BTN_EV_DOUBLE_CLICK) {
        pet_service_post(PET_EV_SHOW_STATS);     /* stats (owner, 2026-12-08: replaces the double tap) */

    } else if (id == BOARD_BTN_ID_BOOT && ev == BOARD_BTN_EV_CLICK) {
        pet_service_post(PET_EV_BTN_BOOT);
    }
}

/* Touch gestures on the face (LVGL task) -> pet events. Left/right swipes are unused for now. */
static void on_gesture(gesture_t g)
{
    switch (g) {
    case GEST_TAP:        pet_service_post(PET_EV_TAP); break;
    case GEST_LONG_PRESS: pet_service_post(PET_EV_LONG_PRESS); break;
    case GEST_SWIPE_UP:   pet_service_post(PET_EV_SWIPE_UP); break;
    case GEST_SWIPE_DOWN: pet_service_post(PET_EV_SWIPE_DOWN); break;
    case GEST_STROKE:     pet_service_post(PET_EV_STROKE); break;
    default:              break;
    }
}

/* Motion events (motion task) -> pet events. Ignored during a game, and with the screen off
 * (board in a pocket) except lying flat: Mochi may doze off on the table with the screen dark.
 * Picking the board up does not turn the screen on (owner, 2026-12-08): tap or a button does. */
static void on_motion(motion_event_t e)
{
    if (game_service_is_running()) {
        return;
    }
    if (e == MOTION_LYING_FLAT) {
        pet_service_post(PET_EV_LYING_FLAT);
        return;
    }
    if (!power_screen_is_on()) {
        return;
    }
    if (e == MOTION_MOVED) {
        pet_service_post(PET_EV_ACTIVITY);       /* held in the hand: don't dim */
        return;
    }
    switch (e) {
    case MOTION_SHAKE:         pet_service_post(PET_EV_SHAKE); break;
    case MOTION_UPSIDE_DOWN:   pet_service_post(PET_EV_UPSIDE_DOWN); break;
    case MOTION_RIGHT_SIDE_UP: pet_service_post(PET_EV_RIGHT_SIDE_UP); break;
    case MOTION_ROCKING:       pet_service_post(PET_EV_ROCKING); break;
    default:                   break;
    }
}

/* Wi-Fi state changes (Wi-Fi event task) and the first clock sync (SNTP task) -> pet events */
static void on_net_state(net_state_t st)
{
    pet_service_post_arg(PET_EV_NET_STATE, (int)st);
}

static void on_time_synced(void)
{
    pet_service_post(PET_EV_TIME_SYNCED);
}

/* Update check / install state changes (OTA task) -> pet events */
static void on_ota(net_ota_state_t st)
{
    pet_service_post_arg(PET_EV_OTA, (int)st);
}

static void nvs_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        /* Standard ESP-IDF recovery: only the "nvs" partition is erased (saved pet is lost). */
        ESP_LOGW(TAG, "NVS unusable (%s): erasing the nvs partition", esp_err_to_name(err));
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}

#ifdef CONFIG_PET_HW_TEST
#define HW_TEST_ALWAYS true
#else
#define HW_TEST_ALWAYS false
#endif

/* PLUS held during start-up selects the hardware test screen.
 * (BOOT can't be used: held at reset it puts the chip in download mode.) */
static bool plus_held_at_boot(void)
{
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << BOARD_BTN_PLUS,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    if (gpio_config(&io) != ESP_OK) {
        return false;
    }
    return gpio_get_level(BOARD_BTN_PLUS) == BOARD_BTN_ACTIVE_LEVEL;
}

void app_main(void)
{
    ESP_LOGI(TAG, "Monster Pet booting");

    /* CPU frequency scaling: 240 MHz while something holds a CPU_FREQ_MAX lock (LVGL rendering,
     * sound rendering, Wi-Fi), 80 MHz otherwise. 80 MHz still runs from the PLL, so APB stays
     * 80 MHz and the LEDC/SPI/I2C timings don't change. No automatic light sleep: power_sleep
     * does that explicitly while the screen is off. */
    const esp_pm_config_t pm = { .max_freq_mhz = 240, .min_freq_mhz = 80, .light_sleep_enable = false };
    ESP_ERROR_CHECK(esp_pm_configure(&pm));

    /* First: hold the battery power latch so the board stays on when running from battery. */
    ESP_ERROR_CHECK(board_battery_init());
    nvs_init();
    const bool hw_test = HW_TEST_ALWAYS || plus_held_at_boot();

    ESP_ERROR_CHECK(board_i2c_init());
    board_i2c_scan();
    ESP_ERROR_CHECK(board_display_init());
    ESP_ERROR_CHECK(board_touch_init());
    ESP_ERROR_CHECK(board_audio_init(hw_test));   /* the mic is only used by the hardware test */
    ESP_ERROR_CHECK(board_imu_init());

    if (hw_test) {
        ESP_ERROR_CHECK(hw_test_run());
        return;
    }

    ESP_ERROR_CHECK(ui_lvgl_init());
#ifdef CONFIG_PET_IMU_CAL
    board_display_set_brightness((uint8_t)power_screen_hw_pct(POWER_SCREEN_DEFAULT_PCT));
    motion_cal_run();
    return;
#endif
    motion_cal_t cal;
    if (motion_store_load(&cal)) {
        motion_store_log(&cal);
    }
    if (!lvgl_port_lock(0)) {
        ESP_LOGE(TAG, "LVGL lock failed");
        return;
    }
    ui_face_seed(esp_random());
    ui_face_create(lv_screen_active());
    ui_face_set_expression((ui_expr_t)CONFIG_PET_UI_START_EXPR);
    lvgl_port_unlock();
    ESP_ERROR_CHECK(power_screen_init(POWER_SCREEN_DEFAULT_PCT));
    ESP_ERROR_CHECK(audio_service_start());
    ESP_ERROR_CHECK(pet_service_start());
    ESP_ERROR_CHECK(input_touch_start(on_gesture));
    if (input_motion_start(on_motion) != ESP_OK) {
        ESP_LOGW(TAG, "motion events off");
    }
    ESP_ERROR_CHECK(game_service_init());
    net_time_init(on_time_synced);      /* time zone before anything reads the clock */
    net_ota_init(on_ota);               /* before Wi-Fi: every session checks for an update */
    if (net_wifi_start(on_net_state) != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi start failed: running without network");
    }
    ESP_ERROR_CHECK(board_buttons_init(on_button, NULL));
    ESP_ERROR_CHECK(power_sleep_init());   /* after the buttons: their pins are wake sources */
    ota_boot_init();   /* last: a new firmware on trial counts only once everything started */
    ESP_LOGI(TAG, "pet running");
}
