#include "game_service.h"
#include "input_motion.h"
#include "pet_service.h"
#include "snack_game.h"
#include "ui_game.h"
#include "audio_service.h"

#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_random.h"

static const char *TAG = "game";

#define STEP_MS 33

static snack_game_t s_game;
static lv_timer_t *s_timer;
static volatile bool s_running;
static uint32_t s_last_ms;

/* LVGL task */
static void step(lv_timer_t *t)
{
    (void)t;
    const uint32_t now = lv_tick_get();
    uint32_t dt = now - s_last_ms;
    s_last_ms = now;
    if (dt > 100) {
        dt = 100; /* after a pause (screen off) don't jump */
    }
    const unsigned ev = snack_game_update(&s_game, dt, input_motion_tilt_x());
    ui_game_render(&s_game);
    if (ev & SG_EV_CAUGHT) {
        audio_play(SFX_CATCH);
    }
    if (ev & SG_EV_OUCH) {
        audio_play(SFX_OUCH);
    }
    if (ev & SG_EV_START) {
        audio_play(SFX_CLICK);
    }
    if (ev & SG_EV_OVER) {
        lv_timer_pause(s_timer);
        ESP_LOGI(TAG, "round over: score %d, lives %d", s_game.score, s_game.lives);
    }
}

/* LVGL task: tap on the result screen */
static void on_done(void)
{
    ui_game_show(false);
    s_running = false;
    pet_service_post_arg(PET_EV_GAME_OVER, s_game.score);
}

esp_err_t game_service_init(void)
{
    if (!lvgl_port_lock(0)) {
        return ESP_FAIL;
    }
    ui_game_create(on_done);
    s_timer = lv_timer_create(step, STEP_MS, NULL);
    lv_timer_pause(s_timer);
    lvgl_port_unlock();
    return ESP_OK;
}

void game_service_begin(void)
{
    if (s_running || !lvgl_port_lock(100)) {
        return;
    }
    s_running = true;
    snack_game_start(&s_game, esp_random());
    s_last_ms = lv_tick_get();
    ui_game_show(true);
    ui_game_render(&s_game);
    lv_timer_resume(s_timer);
    lvgl_port_unlock();
    ESP_LOGI(TAG, "round started");
}

bool game_service_is_running(void)
{
    return s_running;
}
