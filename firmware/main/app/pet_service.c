#include "pet_service.h"
#include "pet.h"
#include "pet_tuning.h"
#include "personality.h"
#include "ui_face.h"
#include "ui_toast.h"

#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs.h"

static const char *TAG = "pet";

#define LOG_EVERY_MS     60000
#define SAVE_EVERY_MS    (5 * 60 * 1000)
#define SAVE_DELAY_MS    2000            /* after an important change */
#define REACTION_MS      2000            /* short expression after an action */
#define STATS_TOAST_MS   3000
#define NVS_NAMESPACE    "pet"
#define NVS_KEY          "state"
#define TIME_VALID_AFTER 1735689600      /* 2025-01-01: anything earlier means "clock not set" */

static QueueHandle_t s_queue;
static pet_state_t s_pet;
static int64_t s_last_tick_us;
static int64_t s_dirty_since_us = -1;   /* -1 = nothing to save */
static int64_t s_last_save_us;
static int64_t s_reaction_until_us;
static pet_mood_t s_shown_mood = (pet_mood_t)-1;

/* ------------------------------------------------------------------ time */

static bool clock_valid(time_t *now)
{
    *now = time(NULL);
    return *now >= TIME_VALID_AFTER;
}

static int minute_of_day(void)
{
    time_t now;
    if (!clock_valid(&now)) {
        return PET_MINUTE_UNKNOWN;
    }
    struct tm lt;
    localtime_r(&now, &lt);
    return lt.tm_hour * 60 + lt.tm_min;
}

/* ------------------------------------------------------------------ NVS */

static bool load(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    pet_state_t tmp;
    size_t len = sizeof(tmp);
    esp_err_t err = nvs_get_blob(h, NVS_KEY, &tmp, &len);
    nvs_close(h);
    if (err != ESP_OK) {
        return false;
    }
    if (len != sizeof(tmp) || tmp.version != PET_STATE_VERSION) {
        ESP_LOGW(TAG, "saved pet has another format (size %u, version %u): starting a new egg", (unsigned)len,
                 tmp.version);
        return false;
    }
    s_pet = tmp;
    return true;
}

static void save(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_blob(h, NVS_KEY, &s_pet, sizeof(s_pet));
        if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        nvs_close(h);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "save failed: %s", esp_err_to_name(err));
        return;
    }
    s_last_save_us = esp_timer_get_time();
    s_dirty_since_us = -1;
    ESP_LOGI(TAG, "saved");
}

static void mark_dirty(void)
{
    if (s_dirty_since_us < 0) {
        s_dirty_since_us = esp_timer_get_time();
    }
}

/* ------------------------------------------------------------------ face */

static ui_expr_t mood_to_expr(pet_mood_t m)
{
    switch (m) {
    case PET_MOOD_HAPPY:  return UI_EXPR_HAPPY;
    case PET_MOOD_SAD:    return UI_EXPR_SAD;
    case PET_MOOD_HUNGRY: return UI_EXPR_HUNGRY;
    case PET_MOOD_SLEEPY: return UI_EXPR_SLEEPY;
    case PET_MOOD_ASLEEP: return UI_EXPR_ASLEEP;
    case PET_MOOD_SICK:   return UI_EXPR_SICK;
    case PET_MOOD_EGG:    return UI_EXPR_EGG;
    default:              return UI_EXPR_NEUTRAL;
    }
}

static void show_expr(ui_expr_t e)
{
    if (lvgl_port_lock(100)) {
        ui_face_set_expression(e);
        lvgl_port_unlock();
    }
}

static void react(ui_expr_t e)
{
    show_expr(e);
    s_reaction_until_us = esp_timer_get_time() + (int64_t)REACTION_MS * 1000;
    s_shown_mood = (pet_mood_t)-1; /* re-apply the mood when the reaction ends */
}

static void show_mood_if_changed(void)
{
    if (esp_timer_get_time() < s_reaction_until_us) {
        return;
    }
    const pet_mood_t m = pet_mood(&s_pet, minute_of_day());
    if (m != s_shown_mood) {
        ESP_LOGI(TAG, "mood %s", pet_mood_name(m));
        show_expr(mood_to_expr(m));
        s_shown_mood = m;
    }
}

static void show_stats(void)
{
    char buf[96];
    snprintf(buf, sizeof(buf), "%s  %s  %s\nfood %d  fun %d  energy %d\nclean %d  health %d%s", s_pet.name,
             pet_stage_name((pet_stage_t)s_pet.stage), pet_mood_name(pet_mood(&s_pet, minute_of_day())),
             (int)s_pet.hunger, (int)s_pet.happiness, (int)s_pet.energy, (int)s_pet.hygiene, (int)s_pet.health,
             s_pet.poop_count ? "  poop!" : "");
    if (lvgl_port_lock(100)) {
        ui_toast_show(buf, STATS_TOAST_MS);
        lvgl_port_unlock();
    }
}

/* ------------------------------------------------------------------ loop */

static void log_stats(void)
{
    ESP_LOGI(TAG, "%s %s age %lu min | food %.1f fun %.1f energy %.1f clean %.1f health %.1f | %s poop %u | %s",
             s_pet.name, pet_stage_name((pet_stage_t)s_pet.stage), (unsigned long)s_pet.age_minutes, s_pet.hunger,
             s_pet.happiness, s_pet.energy, s_pet.hygiene, s_pet.health, s_pet.is_asleep ? "asleep" : "awake",
             s_pet.poop_count, pet_mood_name(pet_mood(&s_pet, minute_of_day())));
}

static void handle(pet_event_t ev)
{
    bool ok = true;
    ui_expr_t yes = UI_EXPR_HAPPY;
    switch (ev) {
    case PET_EV_FEED:
        ok = pet_feed(&s_pet);
        break;
    case PET_EV_PLAY:
        ok = pet_play(&s_pet);
        yes = UI_EXPR_LOVE;
        break;
    case PET_EV_CLEAN:
        ok = pet_clean(&s_pet);
        break;
    case PET_EV_SLEEP_TOGGLE:
        ok = s_pet.is_asleep ? pet_wake(&s_pet) : pet_sleep(&s_pet);
        yes = s_pet.is_asleep ? UI_EXPR_ASLEEP : UI_EXPR_SURPRISED;
        break;
    case PET_EV_STROKE:
        ok = pet_stroke(&s_pet);
        yes = UI_EXPR_LOVE;
        break;
    case PET_EV_SHOW_STATS:
        show_stats();
        return;
    case PET_EV_NEW_EGG:
        pet_init(&s_pet, PET_NAME, esp_random());
        ESP_LOGW(TAG, "new egg requested: old pet replaced");
        save();
        s_reaction_until_us = 0;
        s_shown_mood = (pet_mood_t)-1;
        show_mood_if_changed();
        return;
    }
    static const char *const names[] = { "feed", "play", "clean", "sleep/wake", "stroke", "stats" };
    ESP_LOGI(TAG, "%s: %s", (unsigned)ev < sizeof(names) / sizeof(names[0]) ? names[ev] : "?", ok ? "ok" : "refused");
    if (ok) {
        mark_dirty();
        if (ev == PET_EV_SLEEP_TOGGLE) {
            s_shown_mood = (pet_mood_t)-1; /* sleep state is a mood: show it straight away */
            show_mood_if_changed();
        } else {
            react(yes);
        }
    } else {
        react(UI_EXPR_ANGRY);
    }
}

static void tick(void)
{
    const int64_t now_us = esp_timer_get_time();
    const uint32_t elapsed_s = (uint32_t)((now_us - s_last_tick_us) / 1000000);
    if (elapsed_s > 0) {
        s_last_tick_us += (int64_t)elapsed_s * 1000000;
        const uint8_t stage = s_pet.stage;
        const bool asleep = s_pet.is_asleep;
        pet_update(&s_pet, elapsed_s, minute_of_day());
        time_t now;
        if (clock_valid(&now)) {
            s_pet.last_update_epoch = now;
        }
        if (stage != s_pet.stage || asleep != s_pet.is_asleep) {
            ESP_LOGI(TAG, "now %s, %s", pet_stage_name((pet_stage_t)s_pet.stage), s_pet.is_asleep ? "asleep" : "awake");
            mark_dirty();
            if (stage == PET_STAGE_EGG) {
                ESP_LOGI(TAG, "hatched!");
                react(UI_EXPR_SURPRISED);
            }
        }
    }
    if (s_pet.stage == PET_STAGE_EGG && lvgl_port_lock(100)) {
        const float done = (float)(s_pet.age_minutes * 60 + s_pet.pending_seconds) / (PET_EGG_MINUTES * 60);
        ui_face_set_egg_progress(done);
        lvgl_port_unlock();
    }
    if (s_dirty_since_us >= 0 && now_us - s_dirty_since_us >= (int64_t)SAVE_DELAY_MS * 1000) {
        save();
    } else if (now_us - s_last_save_us >= (int64_t)SAVE_EVERY_MS * 1000) {
        save();
    }
    show_mood_if_changed();
}

static void pet_task(void *arg)
{
    (void)arg;
    int64_t last_log_us = 0;
    for (;;) {
        pet_event_t ev;
        /* Wake for events, and often enough for reactions/saves; pet time advances in tick(). */
        if (xQueueReceive(s_queue, &ev, pdMS_TO_TICKS(500)) == pdTRUE) {
            handle(ev);
        }
        tick(); /* cheap: pet time only moves in whole seconds, minutes inside pet_update */
        const int64_t now_us = esp_timer_get_time();
        if (now_us - last_log_us >= (int64_t)LOG_EVERY_MS * 1000) {
            last_log_us = now_us;
            log_stats();
        }
    }
}

/* LVGL callback (LVGL task): a quick tap on the face shows the stats. */
static void on_tap(lv_event_t *e)
{
    (void)e;
    pet_service_post(PET_EV_SHOW_STATS);
}

esp_err_t pet_service_start(void)
{
    if (load()) {
        ESP_LOGI(TAG, "loaded %s from flash", s_pet.name);
        time_t now;
        if (clock_valid(&now)) {
            time_t last = (time_t)s_pet.last_update_epoch;
            struct tm lt;
            localtime_r(&last, &lt);
            const uint32_t m = pet_catch_up(&s_pet, now, s_pet.last_update_epoch > 0 ? lt.tm_hour * 60 + lt.tm_min
                                                                                    : PET_MINUTE_UNKNOWN);
            ESP_LOGI(TAG, "caught up %lu minutes", (unsigned long)m);
        } else {
            ESP_LOGI(TAG, "clock not set: resuming without catch-up");
        }
    } else {
        pet_init(&s_pet, PET_NAME, esp_random());
        ESP_LOGI(TAG, "a new egg: %s", s_pet.name);
        mark_dirty();
    }

    s_queue = xQueueCreate(16, sizeof(pet_event_t));
    if (s_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }
    s_last_tick_us = esp_timer_get_time();
    s_last_save_us = s_last_tick_us;

    if (lvgl_port_lock(0)) {
        lv_obj_add_event_cb(lv_screen_active(), on_tap, LV_EVENT_SHORT_CLICKED, NULL);
        lvgl_port_unlock();
    }
    log_stats();
    /* Core 1: game logic off the UI core (PLAN.md architecture rules). */
    if (xTaskCreatePinnedToCore(pet_task, "pet", 4096, NULL, 4, NULL, 1) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void pet_service_post(pet_event_t ev)
{
    if (s_queue != NULL && xQueueSend(s_queue, &ev, 0) != pdTRUE) {
        ESP_LOGW(TAG, "event queue full, dropped %d", (int)ev);
    }
}
