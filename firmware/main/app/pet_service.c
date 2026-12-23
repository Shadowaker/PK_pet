#include "pet_service.h"
#include "pet.h"
#include "pet_tuning.h"
#include "personality.h"
#include "audio_service.h"
#include "power_screen.h"
#include "game_service.h"
#include "input_motion.h"
#include "ui_face.h"
#include "ui_status.h"
#include "board_battery.h"
#include "board_buttons.h"
#include "board_touch.h"
#include "power_sleep.h"
#include "ui_settings.h"
#include "net_time.h"
#include "net_wifi.h"
#include "net_ota.h"
#include "ota_boot.h"
#include "ui_menu.h"
#include "ui_stats.h"
#include "ui_toast.h"
#include "ui_update.h"

#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_system.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "sdkconfig.h"
#include "freertos/task.h"
#include "nvs.h"

static const char *TAG = "pet";

#define LOG_EVERY_MS     60000
#define SAVE_EVERY_MS    (5 * 60 * 1000)
#define SAVE_DELAY_MS    2000            /* after an important change */
#define REACTION_MS      2000            /* short expression after an action */
#define DOZE_DROOP_MS    500             /* PWR: eyes droop ... */
#define DOZE_CLOSE_MS    700             /* ... then close, then the screen goes dark */
#define WAKE_PAUSE_MS    300             /* screen on with eyes closed for a moment ... */
#define WAKE_OPEN_MS     800             /* ... then they open slowly */
#define SNORE_EVERY_MS   25000           /* a snore now and then while asleep (screen on) */
#define CALL_EVERY_MS    (20 * 60 * 1000) /* attention call repeat while still needy */
#define BURP_PCT         30              /* chance of a burp after eating */
#define DIM_AFTER_MS     20000           /* no use for this long: dim the screen ... */
#define OFF_AFTER_MS     90000           /* ... and this long: Mochi dozes off, screen off */
#define SLEEP_MAX_MS     30000           /* screen off: light sleep, waking this often for pet time */
#define WAKE_AWAKE_MS    1000            /* after a touch/button wake: stay up for the click etc. */
#define SLEEP_RETRY_MS   200             /* a wake line was already active: try again after this */
#define SYNC_HOUR        4               /* daily clock sync at 04:00 local time ... */
#define SYNC_DAY_S       (24 * 3600)     /* ... or 24 h after the last good one if 04:00 failed */
#define SYNC_NO_CLOCK_S  3600            /* clock not set at all: try every hour */
#define BATT_EVERY_MS    30000
#define BATT_ICON_BELOW  20              /* battery icon on the face at/below this % (or charging) */
#define BATT_LOW         15              /* low-battery reaction at/below this % */
#define BATT_NAG_MS      (10 * 60 * 1000)
/* Empty: switch off (battery power latch) instead of draining the LiPo. 3.40 V smoothed, under
 * load, is near the end of a LiPo's useful charge; 3 readings in a row (BATT_EVERY_MS apart). */
#define BATT_OFF_V       3.40f
#define BATT_OFF_READS   3
#define BYE_MS           3000
#define TOAST_MS         2000
#define BORED_AFTER_MS   (2 * 60 * 60 * 1000)  /* no attention this long: bored when you come back */
#define BORED_SHOW_MS    4000
#define POKE_WINDOW_MS   6000            /* this many pokes within the window annoys it */
#define POKE_ANNOYED     5
#define NVS_NAMESPACE    "pet"
#define NVS_KEY          "state"
#define TIME_VALID_AFTER 1735689600      /* 2025-01-01: anything earlier means "clock not set" */
/* Updates (PLAN.md Phase 8b; owner decisions 2026-12-21) */
#define REMIND_EVERY_MS  (60 * 60 * 1000) /* an update waits: Mochi reminds you hourly ... */
#define REMIND_AFTER_ON_MS 3000          /* ... once the screen has been on this long */
#define REMIND_TOAST_MS  4000
#define UPDATE_MIN_BATT  30              /* install only with this much battery, or charging */
#define UPDATE_FAIL_MS   5000            /* failed update: its screen, then back to the settings */
#define UPDATE_DONE_MS   1500            /* "Done! Restarting..." before the restart */
#define HELLO_AFTER_MS   5000            /* first start of an update: "Updated to x!" after this */

typedef struct {
    pet_event_t ev;
    int arg;
} queued_t;

static QueueHandle_t s_queue;
static TaskHandle_t s_task;
static pet_state_t s_pet;
static int64_t s_last_tick_us;
static int64_t s_dirty_since_us = -1;   /* -1 = nothing to save */
static int64_t s_last_save_us;
static int64_t s_reaction_until_us;
static pet_mood_t s_shown_mood = (pet_mood_t)-1;
static bool s_dark;                      /* screen off: the face stays "asleep" */
static uint32_t s_next_blend_ms;         /* one-off blend time for the next mood change */
static int64_t s_last_snore_us;
static int64_t s_boot_us;                /* when the service started: uptime already simulated */
static bool s_caught_up;                 /* catch-up done (at boot or at the first clock sync) */
static int64_t s_activity_us;            /* last time the owner did something */
static uint32_t s_touch_irqs;            /* touch interrupt count last seen */
static bool s_dimmed;
static bool s_auto_off;                  /* screen went off by itself: a tap wakes it */
static int64_t s_awake_until_us;         /* screen off: no light sleep before this */
static bool s_touch_woke;                /* light sleep ended by a touch (its interrupt was masked) */
#if !CONFIG_PET_SLEEP_ON_USB
static bool s_usb_noted;
#endif
static bool s_sync_by_hand;              /* "Sync now": toast the result */
static bool s_boot_sync_tried;
static int64_t s_last_try_us;            /* clock not set: retry hourly (uptime) */
static time_t s_last_try_epoch, s_last_ok_epoch;
static int s_batt_pct = -1;              /* smoothed; -1 = not read yet */
static float s_batt_v;
static bool s_charging;
static int s_batt_empty_reads;
static int64_t s_last_batt_us, s_last_batt_nag_us;
static int64_t s_last_call_us;
static pet_mood_t s_last_call_mood = (pet_mood_t)-1;
static int64_t s_attention_us;           /* last time the owner played with / cared for Mochi */
static bool s_clock_done;                /* this Wi-Fi session set the clock */
static bool s_check_wanted;              /* "Check for update" pressed: the page shows the progress */
static bool s_installing;                /* "Updating..." screen up: input is ignored */
static int64_t s_update_close_us;        /* failed update: back to the settings at this time (0 = no) */
static int64_t s_last_remind_us;
static int64_t s_screen_on_us;
static bool s_hello_done;
static int s_shown_poops = -1;
static unsigned s_shown_needs;
static int64_t s_pokes_us[POKE_ANNOYED];   /* times of the last pokes (ring) */
static int s_poke_i;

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

static void activity(void);
static void set_dimmed(bool dim);

/* ------------------------------------------------------------------ face */

/* LVGL lock for the pet task; logs when LVGL is busy for too long (the change is then lost). */
static void ui_lock_release(void)
{
    lvgl_port_unlock();
}

static bool ui_lock(const char *what)
{
    if (lvgl_port_lock(100)) {
        return true;
    }
    ESP_LOGW(TAG, "LVGL busy: skipped %s", what);
    return false;
}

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

static void show_expr_ms(ui_expr_t e, uint32_t blend_ms)
{
    if (ui_lock("expression")) {
        ui_face_set_expression_ms(e, blend_ms);
        lvgl_port_unlock();
    }
}

static void show_expr(ui_expr_t e)
{
    show_expr_ms(e, 300);
}

static void react_for(ui_expr_t e, uint32_t ms)
{
    show_expr(e);
    s_reaction_until_us = esp_timer_get_time() + (int64_t)ms * 1000;
    s_shown_mood = (pet_mood_t)-1; /* re-apply the mood when the reaction ends */
}

static void react(ui_expr_t e)
{
    react_for(e, REACTION_MS);
}

static void show_mood_if_changed(void)
{
    if (s_dark || esp_timer_get_time() < s_reaction_until_us) {
        return;
    }
    const pet_mood_t m = pet_mood(&s_pet, minute_of_day());
    if (m != s_shown_mood) {
        ESP_LOGI(TAG, "mood %s", pet_mood_name(m));
        show_expr_ms(mood_to_expr(m), s_next_blend_ms ? s_next_blend_ms : 300);
        s_next_blend_ms = 0;
        s_shown_mood = m;
    }
}

static void toast_ms(const char *text, uint32_t ms)
{
    if (ui_lock("toast")) {
        ui_toast_show(text, ms);
        lvgl_port_unlock();
    }
}

static void toast(const char *text)
{
    toast_ms(text, TOAST_MS);
}

static void fill_stats(ui_stats_data_t *d)
{
    d->name = s_pet.name;
    d->stage = pet_stage_name((pet_stage_t)s_pet.stage);
    d->mood = pet_mood_name(pet_mood(&s_pet, minute_of_day()));
    d->age_minutes = s_pet.age_minutes;
    d->food = (int)s_pet.hunger;
    d->fun = (int)s_pet.happiness;
    d->energy = (int)s_pet.energy;
    d->clean = (int)s_pet.hygiene;
    d->health = (int)s_pet.health;
    d->poop = s_pet.poop_count;
    d->asleep = s_pet.is_asleep;
    d->battery = s_batt_pct;
    d->charging = s_charging;
}

static void show_stats(void)
{
    ui_stats_data_t d;
    fill_stats(&d);
    audio_play(SFX_CLICK);
    if (ui_lock("stats")) {
        ui_menu_close();
        ui_stats_show(&d);
        lvgl_port_unlock();
    }
}

static void refresh_stats_if_open(void)
{
    if (!ui_lock("stats refresh")) {
        return;
    }
    if (ui_stats_is_open()) {
        ui_stats_data_t d;
        fill_stats(&d);
        ui_stats_show(&d);
    }
    lvgl_port_unlock();
}

/* Closes the menu or the stats panel. Returns true if something was open. */
static bool close_overlays(void)
{
    bool was_open = false;
    if (ui_lock("close overlays")) {
        was_open = ui_menu_is_open() || ui_stats_is_open() || ui_settings_is_open();
        ui_menu_close();
        ui_stats_hide();
        ui_settings_hide();
        lvgl_port_unlock();
    }
    return was_open;
}

static void toggle_menu(void)
{
    /* PLUS / swipe up on an open stats or settings panel closes it (like BOOT) */
    bool panel = false;
    if (ui_lock("menu")) {
        panel = ui_stats_is_open() || ui_settings_is_open();
        ui_lock_release();
    }
    if (panel) {
        close_overlays();
        if (net_wifi_state() == NET_SETUP_MODE) {
            net_wifi_setup_stop();
        }
        return;
    }
    if (ui_lock("menu")) {
        if (ui_menu_is_open()) {
            ui_menu_close();
        } else {
            ui_stats_hide();
            ui_menu_open(s_pet.is_asleep);
            audio_play(SFX_CLICK);
        }
        lvgl_port_unlock();
    }
}

/* Why an action was refused, in a few words. */
static const char *refusal(pet_event_t ev)
{
    if (s_pet.stage == PET_STAGE_EGG) {
        return "Still an egg!";
    }
    if (s_pet.is_asleep && ev != PET_EV_CLEAN) {
        return "Shh... sleeping";
    }
    if (ev == PET_EV_PLAY) {
        return "Too tired to play";
    }
    if (ev == PET_EV_MEDICINE) {
        return "I'm not sick!";
    }
    return "Not now";
}

static void poke(void)
{
    if (s_pet.stage == PET_STAGE_EGG || s_pet.is_asleep) {
        return; /* a tap on the egg or a sleeper does nothing */
    }
    const int64_t now = esp_timer_get_time();
    s_attention_us = now;
    s_pokes_us[s_poke_i] = now;
    s_poke_i = (s_poke_i + 1) % POKE_ANNOYED;
    int recent = 0;
    for (int i = 0; i < POKE_ANNOYED; i++) {
        recent += s_pokes_us[i] != 0 && now - s_pokes_us[i] <= (int64_t)POKE_WINDOW_MS * 1000;
    }
    if (recent >= POKE_ANNOYED) {
        react(UI_EXPR_ANGRY);
        toast("Stop poking!");
        audio_play(SFX_ANGRY);
    } else {
        react(UI_EXPR_HAPPY); /* giggle */
        audio_play(SFX_GIGGLE);
    }
}

/* ------------------------------------------------------------------ loop */

static void log_stats(void)
{
    ESP_LOGI(TAG, "%s %s age %lu min | food %.1f fun %.1f energy %.1f clean %.1f health %.1f | %s poop %u | %s",
             s_pet.name, pet_stage_name((pet_stage_t)s_pet.stage), (unsigned long)s_pet.age_minutes, s_pet.hunger,
             s_pet.happiness, s_pet.energy, s_pet.hygiene, s_pet.health, s_pet.is_asleep ? "asleep" : "awake",
             s_pet.poop_count, pet_mood_name(pet_mood(&s_pet, minute_of_day())));
    uint32_t sleeps, asleep_s;
    power_sleep_totals(&sleeps, &asleep_s);
    ESP_LOGI(TAG, "power: up %lu s, light sleep %lu times, %lu s asleep, battery %d %% | pet stack free %u B",
             (unsigned long)(esp_timer_get_time() / 1000000), (unsigned long)sleeps, (unsigned long)asleep_s,
             s_batt_pct, s_task != NULL ? (unsigned)uxTaskGetStackHighWaterMark(s_task) : 0);
}

static void do_action(pet_event_t ev)
{
    bool ok = false;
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
    case PET_EV_MEDICINE:
        ok = pet_medicine(&s_pet);
        yes = UI_EXPR_SURPRISED;   /* yuck */
        break;
    default:
        return;
    }
    const char *name = ev == PET_EV_FEED ? "feed" : ev == PET_EV_PLAY ? "play" : ev == PET_EV_CLEAN ? "clean"
                     : ev == PET_EV_SLEEP_TOGGLE ? "sleep/wake" : ev == PET_EV_MEDICINE ? "medicine" : "stroke";
    ESP_LOGI(TAG, "%s: %s", name, ok ? "ok" : "refused");
    if (ok) {
        mark_dirty();
        s_attention_us = esp_timer_get_time();
        switch (ev) {
        case PET_EV_FEED:
            audio_play(SFX_EAT);
            if (esp_random() % 100 < BURP_PCT) {
                audio_play(SFX_BURP);
            }
            break;
        case PET_EV_PLAY:         audio_play(SFX_GIGGLE); break;
        case PET_EV_CLEAN:        audio_play(SFX_HAPPY); break;
        case PET_EV_SLEEP_TOGGLE: audio_play(s_pet.is_asleep ? SFX_YAWN : SFX_CHIRP); break;
        case PET_EV_MEDICINE:
            audio_play(SFX_SURPRISED);
            toast("Yuck! ...but better");
            break;
        default:                  audio_play(SFX_CHIRP); break;   /* stroke */
        }
        if (ev == PET_EV_SLEEP_TOGGLE) {
            s_shown_mood = (pet_mood_t)-1; /* sleep state is a mood: show it straight away */
            show_mood_if_changed();
        } else {
            react(yes);
        }
        refresh_stats_if_open();
    } else if (ev != PET_EV_STROKE) {
        react(UI_EXPR_ANGRY);
        audio_play(SFX_ANGRY);
        toast(refusal(ev));
    }
}

/* Nobody played with or cared for Mochi for BORED_AFTER_MS while it was daytime: it tells you
 * when you come back (screen on). Counts once: the attention clock restarts. */
static bool bored_now(void)
{
    const int64_t now = esp_timer_get_time();
    if (pet_is_night(minute_of_day()) || now - s_attention_us < (int64_t)BORED_AFTER_MS * 1000) {
        return false;
    }
    s_attention_us = now;
    return true;
}

/* PWR: Mochi dozes off, then the screen goes dark; or the screen lights up and Mochi opens its
 * eyes. Only the look: the pet's real sleep state doesn't change. */
static void screen_button(void)
{
    if (power_screen_is_on()) {
        close_overlays();
        if (!game_service_is_running() && s_pet.stage != PET_STAGE_EGG && !s_pet.is_asleep) {
            show_expr_ms(UI_EXPR_SLEEPY, DOZE_DROOP_MS);
            audio_play(SFX_YAWN);
            vTaskDelay(pdMS_TO_TICKS(DOZE_DROOP_MS + 100));
            show_expr_ms(UI_EXPR_ASLEEP, DOZE_CLOSE_MS);
            vTaskDelay(pdMS_TO_TICKS(DOZE_CLOSE_MS + 400));
        }
        s_dark = true;
        s_dimmed = false;
        power_screen_set(false);
        audio_set_alerts_only(true);   /* dark: only the warning may sound */
    } else {
        power_screen_set(true);              /* eyes still closed (or the egg) */
        s_auto_off = false;
        uint32_t sleeps, asleep_s;
        power_sleep_totals(&sleeps, &asleep_s);
        ESP_LOGI(TAG, "light sleep so far: %lu times, %lu s", (unsigned long)sleeps, (unsigned long)asleep_s);
        set_dimmed(false);                   /* full brightness and frame rate */
        s_activity_us = esp_timer_get_time();
        s_screen_on_us = s_activity_us;
        audio_set_alerts_only(false);
        vTaskDelay(pdMS_TO_TICKS(WAKE_PAUSE_MS));
        s_dark = false;
        s_reaction_until_us = 0;
        s_shown_mood = (pet_mood_t)-1;
        s_next_blend_ms = WAKE_OPEN_MS;      /* eyes open slowly into the mood */
        show_mood_if_changed();
        if (s_pet.stage != PET_STAGE_EGG && !s_pet.is_asleep) {
            if (bored_now()) {
                react_for(UI_EXPR_SAD, BORED_SHOW_MS);   /* after the eyes opened */
                toast("I'm bored... play with me?");
                audio_play(SFX_WHINE);
            } else {
                audio_play(SFX_CHIRP);
            }
        }
        input_motion_set_low_power(false);   /* full-rate motion again (~100 ms) */
    }
}

/* ------------------------------------------------------------------ settings, Wi-Fi, clock */

/* "today 14:32" / "Mon 14:32" when the clock was set, else "12 min ago" from the uptime. */
static void when_text(time_t t, int64_t t_us, char *buf, size_t len)
{
    time_t now;
    if (t > 0 && clock_valid(&now)) {
        struct tm a, b;
        localtime_r(&t, &a);
        localtime_r(&now, &b);
        strftime(buf, len, a.tm_yday == b.tm_yday && a.tm_year == b.tm_year ? "today %H:%M" : "%a %H:%M", &a);
        return;
    }
    const int min = (int)((esp_timer_get_time() - t_us) / 60000000);
    if (min < 1) {
        snprintf(buf, len, "just now");
    } else if (min < 120) {
        snprintf(buf, len, "%d min ago", min);
    } else {
        snprintf(buf, len, "%d h ago", min / 60);
    }
}

/* The offered update is one that already failed to start here (and was rolled back). */
static bool update_failed_before(const net_ota_status_t *st)
{
    return st->latest[0] != '\0' && strcmp(st->latest, ota_boot_rolled_back()) == 0;
}

/* Settings page 4 "Updates": status text and what the button does. */
static void update_page(char *status, size_t n, ui_update_button_t *btn, char *btn_text, size_t bn)
{
    net_ota_status_t st;
    net_ota_status(&st);
    const net_state_t ns = net_wifi_state();
    char when[24] = "";
    if (st.checked_us > 0) {
        when_text(st.checked, st.checked_us, when, sizeof(when));
    }
    *btn = UI_UPD_CHECK;
    btn_text[0] = '\0';
    if (st.state == NET_OTA_CHECKING || (s_check_wanted && (ns == NET_CONNECTING || ns == NET_CONNECTED))) {
        snprintf(status, n, "%s", st.state == NET_OTA_CHECKING ? "Asking GitHub..." : "Connecting to Wi-Fi...");
        *btn = UI_UPD_BUSY;
        snprintf(btn_text, bn, "Checking...");
    } else if (st.installable) {
        *btn = UI_UPD_INSTALL;
        if (update_failed_before(&st)) {
            snprintf(status, n, "%s didn't start last time:\nMochi went back to %s", st.latest,
                     esp_app_get_description()->version);
            snprintf(btn_text, bn, "Try again");
        } else if (st.state == NET_OTA_INSTALL_FAILED) {
            snprintf(status, n, "%s is ready, but the last\ntry failed: %s", st.latest, st.error);
            snprintf(btn_text, bn, "Try again");
        } else {
            snprintf(status, n, "%s is ready!%s%s", st.latest, st.notes[0] != '\0' ? "\n" : "", st.notes);
            snprintf(btn_text, bn, "Install %s", st.latest);
        }
    } else {
        switch (st.state) {
        case NET_OTA_UP_TO_DATE:
            snprintf(status, n, "Up to date\nchecked %s", when);
            break;
        case NET_OTA_NONE_PUBLISHED:
            snprintf(status, n, "No release published yet\nchecked %s", when);
            break;
        case NET_OTA_USB_ONLY:
            snprintf(status, n, "%s is out, but it needs\na USB cable to install", st.latest);
            break;
        case NET_OTA_CHECK_FAILED:
            snprintf(status, n, "Couldn't check:\n%s", st.error);
            break;
        default:
            snprintf(status, n, "%s", ns == NET_NOT_SET_UP ? "Set up Wi-Fi first\nto look for updates" : "Not checked yet");
            break;
        }
    }
}

static void show_settings(void)
{
    char wifi[64], clock[16], date[32], ssid[33];
    const net_state_t st = net_wifi_state();
    net_wifi_ssid(ssid, sizeof(ssid));
    const time_t synced = net_time_last_sync();
    char when[24] = "";
    if (synced > 0) {
        struct tm st_tm, now_tm;
        const time_t now = time(NULL);
        localtime_r(&synced, &st_tm);
        localtime_r(&now, &now_tm);
        strftime(when, sizeof(when), st_tm.tm_yday == now_tm.tm_yday ? "%H:%M" : "%a %H:%M", &st_tm);
    }
    switch (st) {
    case NET_CONNECTED:
    case NET_CONNECTING: snprintf(wifi, sizeof(wifi), "Syncing with %s...", ssid); break;
    case NET_OFFLINE:    snprintf(wifi, sizeof(wifi), "Can't reach %s", ssid); break;
    case NET_IDLE:
        if (synced > 0) {
            snprintf(wifi, sizeof(wifi), "%s - synced %s", ssid, when);
        } else {
            snprintf(wifi, sizeof(wifi), "%s - not synced yet", ssid);
        }
        break;
    default:             snprintf(wifi, sizeof(wifi), "Not set up"); break;
    }
    if (net_time_valid()) {
        const time_t now = time(NULL);
        struct tm lt;
        localtime_r(&now, &lt);
        strftime(clock, sizeof(clock), "%H:%M", &lt);
        strftime(date, sizeof(date), "%a %e %b", &lt);
    } else {
        snprintf(clock, sizeof(clock), "--:--");
        snprintf(date, sizeof(date), "needs Wi-Fi to know the time");
    }
    char upd[160], upd_btn[32];
    ui_update_button_t upd_mode;
    update_page(upd, sizeof(upd), &upd_mode, upd_btn, sizeof(upd_btn));
    const esp_app_desc_t *app = esp_app_get_description();
    const ui_settings_data_t d = {
        .wifi = wifi, .clock = clock, .date = date, .zone = net_time_zone_label(net_time_zone_get()),
        .volume = audio_get_volume(), .brightness = power_screen_get_brightness(),
        .setup_mode = st == NET_SETUP_MODE, .setup_ssid = NET_SETUP_AP_SSID, .setup_ip = NET_SETUP_AP_IP,
        .version = app->version, .built = app->date, .update = upd, .update_button = upd_mode,
        .update_button_text = upd_btn,
    };
    if (ui_lock("settings")) {
        ui_menu_close();
        ui_stats_hide();
        ui_settings_show(&d);
        ui_lock_release();
    }
}

static bool settings_open(void)
{
    bool open = false;
    if (ui_lock("settings check")) {
        open = ui_settings_is_open();
        ui_lock_release();
    }
    return open;
}

static void new_egg(void)
{
    pet_init(&s_pet, PET_NAME, esp_random());
    ESP_LOGW(TAG, "new egg requested: old pet replaced");
    time_t now;
    if (clock_valid(&now)) {
        s_pet.last_update_epoch = now;
    }
    save();
    close_overlays();
    s_reaction_until_us = 0;
    s_shown_mood = (pet_mood_t)-1;
    show_mood_if_changed();
}

/* ------------------------------------------------------------------ updates */

/* The Wi-Fi session can end once the clock is set and no update check or install runs. */
static void end_session_if_done(void)
{
    if (net_wifi_state() == NET_CONNECTED && s_clock_done && !net_ota_busy() && !s_installing) {
        net_wifi_sync_done();   /* -> NET_IDLE, radio off */
    }
}

/* "Check for update": every Wi-Fi session checks, so start one (or ask in the running one). */
static void update_check(void)
{
    const net_state_t ns = net_wifi_state();
    if (ns == NET_NOT_SET_UP) {
        toast("Set up Wi-Fi first");
        return;
    }
    if (ns == NET_SETUP_MODE) {
        return;
    }
    s_check_wanted = true;
    if (ns == NET_CONNECTED) {
        net_ota_check();
    } else if (ns != NET_CONNECTING) {
        net_wifi_sync();   /* -> NET_CONNECTED -> check */
    }
    show_settings();
}

static void update_failed(const char *why)
{
    char line[96];
    snprintf(line, sizeof(line), "Sorry: %s.\nMochi keeps %s.", why, esp_app_get_description()->version);
    ESP_LOGW(TAG, "update failed: %s", why);
    if (ui_lock("update result")) {
        ui_update_result(false, line);
        ui_lock_release();
    }
    audio_play(SFX_WHINE);
    s_update_close_us = esp_timer_get_time() + (int64_t)UPDATE_FAIL_MS * 1000;
    net_wifi_sync_done();   /* ends the session if one runs: radio off */
}

/* Connected (or a check just ended in the session): download and install. */
static void update_install_now(void)
{
    if (net_ota_busy()) {
        return;   /* this session's check runs first; its end calls here again */
    }
    net_wifi_session_keep();   /* no 45 s limit for the download */
    if (!net_ota_install()) {
        update_failed("there is nothing to install");
    }
}

/* "Install x.y.z": pet saved, the "Updating..." screen, then a Wi-Fi session for the download. */
static void update_install(const net_ota_status_t *st)
{
    const net_state_t ns = net_wifi_state();
    if (ns == NET_NOT_SET_UP || ns == NET_SETUP_MODE) {
        toast("Set up Wi-Fi first");
        return;
    }
    if (!s_charging && s_batt_pct >= 0 && s_batt_pct < UPDATE_MIN_BATT) {
        toast("Charge me first (30 %)");
        audio_play(SFX_WHINE);
        return;
    }
    ESP_LOGI(TAG, "update to %s: pet saved first", st->latest);
    save();
    s_installing = true;
    s_update_close_us = 0;
    close_overlays();
    if (ui_lock("update screen")) {
        ui_update_show(esp_app_get_description()->version, st->latest);
        ui_lock_release();
    }
    if (ns == NET_CONNECTED) {
        update_install_now();
    } else if (ns != NET_CONNECTING) {
        net_wifi_sync();   /* -> NET_CONNECTED -> update_install_now() */
    }
}

static void update_button(void)
{
    if (s_installing || net_ota_busy()) {
        return;
    }
    net_ota_status_t st;
    net_ota_status(&st);
    if (st.installable) {
        update_install(&st);
    } else {
        update_check();
    }
}

/* A check or an install changed state (net_ota task, via the queue). */
static void ota_event(net_ota_state_t st)
{
    switch (st) {
    case NET_OTA_IDLE:
    case NET_OTA_CHECKING:
    case NET_OTA_INSTALLING:
        break;
    case NET_OTA_INSTALLED:
        if (ui_lock("update result")) {
            ui_update_result(true, "Done! Restarting...");
            ui_lock_release();
        }
        audio_play(SFX_HAPPY);
        save();
        vTaskDelay(pdMS_TO_TICKS(UPDATE_DONE_MS));
        ESP_LOGW(TAG, "restarting into the new firmware");
        esp_restart();
        break;
    case NET_OTA_INSTALL_FAILED: {
        net_ota_status_t s;
        net_ota_status(&s);
        update_failed(s.error);
        break;
    }
    default:   /* a check ended */
        s_check_wanted = false;
        if (s_installing) {
            update_install_now();   /* Install was pressed while this session's check ran */
            break;
        }
        if (st == NET_OTA_AVAILABLE && settings_open()) {
            s_last_remind_us = esp_timer_get_time();   /* seen on the Updates page: no reminder now */
        }
        end_session_if_done();
        break;
    }
    if (settings_open()) {
        show_settings();
    }
}

/* Failed update screen: back to the settings after a while. Installing: the progress. */
static void update_screen_tick(int64_t now_us)
{
    if (s_update_close_us != 0) {
        if (now_us >= s_update_close_us) {
            s_update_close_us = 0;
            s_installing = false;
            if (ui_lock("update close")) {
                ui_update_hide();
                ui_lock_release();
            }
            s_activity_us = now_us;
            show_settings();   /* back on the Updates page, which says what happened */
        }
        return;
    }
    net_ota_status_t st;
    net_ota_status(&st);
    if (st.state != NET_OTA_INSTALLING) {
        return;   /* still joining the Wi-Fi: the screen says so */
    }
    const char *line = st.progress < 0 ? "Connecting to GitHub..." : st.progress >= 99 ? "Checking the signature..."
                                                                                     : "Downloading...";
    if (ui_lock("update progress")) {
        ui_update_progress(st.progress, line);
        ui_lock_release();
    }
}

/* An update waits: Mochi reminds you every hour (not at night, in a game or over a menu; with the
 * screen off, soon after it comes on). Also says hello on the first start of an update. */
static void update_reminder_tick(int64_t now_us)
{
    char buf[64];
    if (!s_hello_done && now_us - s_boot_us >= (int64_t)HELLO_AFTER_MS * 1000) {
        s_hello_done = true;
        if (ota_boot_just_updated() && power_screen_is_on()) {
            snprintf(buf, sizeof(buf), "Updated to %s!", esp_app_get_description()->version);
            toast_ms(buf, REMIND_TOAST_MS);
            audio_play(SFX_HAPPY);
        }
    }
    if (s_installing || !power_screen_is_on() || s_dark || game_service_is_running() ||
        now_us - s_screen_on_us < (int64_t)REMIND_AFTER_ON_MS * 1000 ||
        (s_last_remind_us != 0 && now_us - s_last_remind_us < (int64_t)REMIND_EVERY_MS * 1000) ||
        pet_is_night(minute_of_day())) {
        return;
    }
    net_ota_status_t st;
    net_ota_status(&st);
    if (!st.installable || update_failed_before(&st)) {
        return;
    }
    bool overlay = true;
    if (ui_lock("reminder")) {
        overlay = ui_menu_is_open() || ui_stats_is_open() || ui_settings_is_open();
        ui_lock_release();
    }
    if (overlay) {
        return;
    }
    s_last_remind_us = now_us;
    ESP_LOGI(TAG, "reminder: update %s is waiting", st.latest);
    snprintf(buf, sizeof(buf), "Update %s is ready!\nSettings > Updates", st.latest);
    toast_ms(buf, REMIND_TOAST_MS);
    audio_play(SFX_CHIRP);
    if (s_pet.stage != PET_STAGE_EGG && !s_pet.is_asleep) {
        react_for(UI_EXPR_SURPRISED, REMIND_TOAST_MS);
    }
}

static void settings_action(int arg)
{
    const ui_settings_action_t a = (ui_settings_action_t)(arg / 1000);
    const int v = arg % 1000;
    switch (a) {
    case UI_SET_WIFI_SETUP:
        net_wifi_setup_start();     /* scans first: takes a couple of seconds */
        show_settings();
        break;
    case UI_SET_WIFI_CANCEL:
        net_wifi_setup_stop();
        show_settings();
        break;
    case UI_SET_WIFI_SYNC:
        if (net_wifi_sync()) {
            s_sync_by_hand = true;
            toast("Syncing the clock...");
        } else {
            toast(net_wifi_state() == NET_NOT_SET_UP ? "Set up Wi-Fi first" : "Already syncing");
        }
        show_settings();
        break;
    case UI_SET_VOLUME:
        audio_set_volume(v);
        audio_play(SFX_CHIRP);
        break;
    case UI_SET_BRIGHTNESS:
        power_screen_set_brightness(v);
        break;
    case UI_SET_RESET_PET:
        new_egg();
        break;
    case UI_SET_TZ_PREV:
    case UI_SET_TZ_NEXT: {
        const int n = net_time_zone_count();
        net_time_zone_set((net_time_zone_get() + (a == UI_SET_TZ_NEXT ? 1 : n - 1)) % n);
        show_settings();   /* the clock follows the new zone at once */
        break;
    }
    case UI_SET_UPDATE:
        update_button();
        break;
    case UI_SET_CLOSE:
        if (net_wifi_state() == NET_SETUP_MODE) {
            net_wifi_setup_stop();  /* leaving the screen ends setup mode */
        }
        break;
    }
}

/* The clock just became valid (first SNTP sync after boot): apply the time Mochi was switched
 * off, i.e. since the last saved update minus what already ran since boot. */
static void clock_arrived(void)
{
    time_t now;
    if (!clock_valid(&now)) {
        return;
    }
    if (!s_caught_up && s_pet.last_update_epoch > 0) {
        const int64_t ran_s = (esp_timer_get_time() - s_boot_us) / 1000000;
        const int64_t off_s = (int64_t)now - s_pet.last_update_epoch - ran_s;
        if (off_s > 60) {
            const time_t off_start = (time_t)(s_pet.last_update_epoch);
            struct tm lt;
            localtime_r(&off_start, &lt);
            s_pet.last_update_epoch = (int64_t)now - off_s;
            const uint32_t m = pet_catch_up(&s_pet, now, lt.tm_hour * 60 + lt.tm_min);
            ESP_LOGI(TAG, "clock set: caught up %lu minutes of being switched off", (unsigned long)m);
            mark_dirty();
            s_shown_mood = (pet_mood_t)-1;
        }
    }
    s_caught_up = true;
    s_pet.last_update_epoch = now;
    mark_dirty();
    if (settings_open()) {
        show_settings();
    }
}

static void game_request(void)
{
    if (!input_motion_available()) {
        toast("Needs the motion calibration");
    } else if (!pet_play_game_allowed(&s_pet)) {
        react(UI_EXPR_ANGRY);
        toast(refusal(PET_EV_PLAY));
    } else {
        close_overlays();
        game_service_begin();
    }
}

static void game_over(int score)
{
    if (pet_play_game(&s_pet, score)) {
        ESP_LOGI(TAG, "game: score %d", score);
        s_attention_us = esp_timer_get_time();
        mark_dirty();
        react_for(score >= 6 ? UI_EXPR_LOVE : UI_EXPR_HAPPY, 3000);
        audio_play(SFX_HAPPY);
        char buf[40];
        snprintf(buf, sizeof(buf), "Score %d: Mochi loved it!", score);
        toast(buf);
    }
}

static void handle(pet_event_t ev, int arg)
{
    ESP_LOGD(TAG, "event %d (arg %d)", (int)ev, arg);
    if (s_installing && ev != PET_EV_NET_STATE && ev != PET_EV_TIME_SYNCED && ev != PET_EV_OTA) {
        ESP_LOGI(TAG, "updating: event %d ignored", (int)ev);   /* nothing may interrupt it */
        return;
    }
    if (ev != PET_EV_NET_STATE && ev != PET_EV_TIME_SYNCED && ev != PET_EV_GAME_OVER &&
        ev != PET_EV_LYING_FLAT && ev != PET_EV_BTN_PWR && ev != PET_EV_OTA) {
        activity();               /* the owner did something */
    }
    switch (ev) {
    case PET_EV_ACTIVITY:
        if (!power_screen_is_on() && s_auto_off) {
            screen_button();      /* button while off by itself: wake */
        }
        break;
    case PET_EV_BTN_PWR:
        screen_button();
        break;
    case PET_EV_GAME_REQUEST:
        game_request();
        break;
    case PET_EV_GAME_OVER:
        game_over(arg);
        break;
    case PET_EV_FEED:
    case PET_EV_PLAY:
    case PET_EV_CLEAN:
    case PET_EV_SLEEP_TOGGLE:
    case PET_EV_MEDICINE:
        do_action(ev);
        break;
    case PET_EV_SHOW_STATS:
        show_stats();
        break;
    case PET_EV_NEW_EGG:
        new_egg();
        break;
    case PET_EV_SETTINGS:
        show_settings();
        break;
    case PET_EV_SETTINGS_ACTION:
        settings_action(arg);
        break;
    case PET_EV_NET_STATE:
        if (arg == NET_CONNECTED) {
            net_time_sync_begin();     /* joined: ask the time server ... */
            if (s_installing) {
                update_install_now();  /* ... and download the update */
            } else {
                net_ota_check();       /* ... and look for an update (every session) */
            }
        } else if (arg == NET_IDLE || arg == NET_OFFLINE) {
            net_time_sync_end();       /* session over, radio off */
            s_clock_done = false;
            if (s_sync_by_hand && settings_open()) {
                toast(arg == NET_IDLE ? "Clock synced!" : "Can't reach Wi-Fi");
            } else if (s_check_wanted && arg == NET_OFFLINE && settings_open()) {
                toast("Can't reach Wi-Fi");   /* "Check for update" never got online */
            }
            s_sync_by_hand = false;
            if (!net_ota_busy()) {
                s_check_wanted = false;
            }
            if (s_installing && s_update_close_us == 0 && !net_ota_busy()) {
                update_failed("can't reach the Wi-Fi");   /* the session ended before the download */
            }
        }
        if (settings_open()) {
            show_settings();
        }
        break;
    case PET_EV_TIME_SYNCED:
        clock_arrived();
        s_last_ok_epoch = time(NULL);
        s_clock_done = true;
        end_session_if_done();         /* -> NET_IDLE, radio off (unless an update check runs) */
        break;
    case PET_EV_OTA:
        ota_event((net_ota_state_t)arg);
        break;
    case PET_EV_TAP:
        if (!close_overlays()) {
            poke();
        }
        break;
    case PET_EV_LONG_PRESS:
        if (!close_overlays()) {
            do_action(PET_EV_SLEEP_TOGGLE);
        }
        break;
    case PET_EV_SWIPE_UP:
    case PET_EV_BTN_PLUS:
        toggle_menu();
        break;
    case PET_EV_SWIPE_DOWN:
    case PET_EV_BTN_BOOT:
        close_overlays();
        if (net_wifi_state() == NET_SETUP_MODE) {
            net_wifi_setup_stop();
        }
        break;
    case PET_EV_STROKE:
        do_action(PET_EV_STROKE);
        break;
    case PET_EV_SHAKE:
        if (s_pet.stage == PET_STAGE_EGG) {
            break; /* an egg ignores it (it wobbles on its own) */
        }
        if (s_pet.is_asleep && pet_wake(&s_pet)) {
            mark_dirty();
            toast("Whoa! Who woke me?");
        }
        react_for(UI_EXPR_DIZZY, 3000);
        audio_play(SFX_SURPRISED);
        break;
    case PET_EV_UPSIDE_DOWN:
        if (s_pet.stage != PET_STAGE_EGG && !s_pet.is_asleep) {
            react_for(UI_EXPR_SURPRISED, 60000); /* until turned back */
            toast("Hey! Upside down!");
            audio_play(SFX_SURPRISED);
        }
        break;
    case PET_EV_RIGHT_SIDE_UP:
        if (esp_timer_get_time() < s_reaction_until_us) {
            s_reaction_until_us = 0; /* end the surprise, back to the mood */
        }
        break;
    case PET_EV_ROCKING:
        if (s_pet.stage == PET_STAGE_EGG || s_pet.is_asleep) {
            break;
        }
        if (pet_mood(&s_pet, minute_of_day()) == PET_MOOD_SLEEPY && pet_sleep(&s_pet)) {
            ESP_LOGI(TAG, "rocked to sleep");
            mark_dirty();
            toast("Zzz...");
            audio_play(SFX_YAWN);
            s_reaction_until_us = 0;
            s_shown_mood = (pet_mood_t)-1;
        } else {
            react(UI_EXPR_LOVE);
            audio_play(SFX_CHIRP);
            s_attention_us = esp_timer_get_time();
        }
        break;
    case PET_EV_LYING_FLAT:
        /* Only a sleepy Mochi (tired, or night) dozes off on the table (owner, 2026-12-08) */
        if (pet_mood(&s_pet, minute_of_day()) == PET_MOOD_SLEEPY && pet_sleep(&s_pet)) {
            ESP_LOGI(TAG, "lying flat: dozed off");
            mark_dirty();
            close_overlays();
            toast("Zzz... cosy");
            audio_play(SFX_YAWN);
            s_reaction_until_us = 0;
            s_shown_mood = (pet_mood_t)-1;
            refresh_stats_if_open();
        }
        break;
    default:
        break;
    }
}

/* Snores while asleep (screen on), and calls for attention when needy: once on entering the
 * mood, then every CALL_EVERY_MS while it lasts. Quiet at night (once the clock is known). */
static void sounds_of_life(int64_t now_us)
{
    if (s_pet.stage == PET_STAGE_EGG || game_service_is_running() || s_installing) {
        return;
    }
    const int mod = minute_of_day();
    if (s_pet.is_asleep) {
        if (power_screen_is_on() && now_us - s_last_snore_us >= (int64_t)SNORE_EVERY_MS * 1000) {
            s_last_snore_us = now_us;
            audio_play(SFX_SNORE);
        }
        return;
    }
    const pet_mood_t m = pet_mood(&s_pet, mod);
    const bool needy = m == PET_MOOD_HUNGRY || m == PET_MOOD_SICK || m == PET_MOOD_SAD;
    if (!needy) {
        s_last_call_mood = (pet_mood_t)-1;
        return;
    }
    if (pet_is_night(mod)) {
        return;
    }
    if (m != s_last_call_mood || now_us - s_last_call_us >= (int64_t)CALL_EVERY_MS * 1000) {
        s_last_call_mood = m;
        s_last_call_us = now_us;
        ESP_LOGI(TAG, "calling: %s", pet_mood_name(m));
        /* Hungry and sick get the warning (it also sounds with the screen off); sad gets a whine. */
        audio_play(m == PET_MOOD_SAD ? SFX_WHINE : SFX_ALERT);
    }
}

/* ------------------------------------------------------------------ power */

/* Dimmed: backlight down and the face at half frame rate */
static void set_dimmed(bool dim)
{
    power_screen_dim(dim);
    if (ui_lock("face rate")) {
        ui_face_set_slow(dim);
        lvgl_port_unlock();
    }
    s_dimmed = dim;
}

static void activity(void)
{
    s_activity_us = esp_timer_get_time();
    if (s_dimmed && power_screen_is_on()) {
        set_dimmed(false);
    }
}

/* Dim after DIM_AFTER_MS, doze off + screen off after OFF_AFTER_MS of no use. While the screen is
 * off by itself, a tap wakes it (touch interrupts keep counting). A PWR-off stays off until PWR. */
static void power_tick(int64_t now_us)
{
    const uint32_t irqs = board_touch_irq_count();
    const bool touched = irqs != s_touch_irqs || s_touch_woke;
    s_touch_irqs = irqs;
    s_touch_woke = false;

    if (!power_screen_is_on()) {
        if (s_auto_off && touched) {
            ESP_LOGI(TAG, "tap: screen on");
            screen_button();
        }
        return;
    }
    if (touched) {
        activity();
    }
    if (game_service_is_running() || net_wifi_state() == NET_SETUP_MODE || s_installing) {
        s_activity_us = now_us;   /* never dim during a game, the Wi-Fi setup or an update */
        return;
    }
    const int64_t idle_ms = (now_us - s_activity_us) / 1000;
    if (idle_ms >= OFF_AFTER_MS) {
        ESP_LOGI(TAG, "idle: screen off");
        screen_button();          /* Mochi dozes off, screen goes dark */
        s_auto_off = true;
    } else if (idle_ms >= DIM_AFTER_MS && !s_dimmed) {
        set_dimmed(true);
    }
}

/* Battery empty: Mochi says goodbye (if the screen is on), the pet is saved, and the board
 * switches its own power off. On USB power the latch can't cut the power: carry on. */
static void battery_shutdown(void)
{
    ESP_LOGW(TAG, "battery empty (%.2f V): saving and switching off", s_batt_v);
    if (power_screen_is_on()) {
        close_overlays();
        react_for(UI_EXPR_SLEEPY, BYE_MS);
        toast("Bye... charge me!");
        audio_play(SFX_ALERT);
        vTaskDelay(pdMS_TO_TICKS(BYE_MS));
    }
    save();
    const bool was_on = power_screen_is_on();
    power_screen_set(false);
    vTaskDelay(pdMS_TO_TICKS(200));
    board_battery_power_off();
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGW(TAG, "still powered (USB?): carrying on");
    power_screen_set(was_on);
    s_batt_empty_reads = 0;
}

/* Battery every BATT_EVERY_MS: smoothed %, icon on the face, low-battery reaction. */
static void battery_tick(int64_t now_us)
{
    if (s_last_batt_us != 0 && now_us - s_last_batt_us < (int64_t)BATT_EVERY_MS * 1000) {
        return;
    }
    s_last_batt_us = now_us;
    float v;
    if (board_battery_voltage(&v) != ESP_OK) {
        return;
    }
    s_batt_v = s_batt_pct < 0 ? v : s_batt_v * 0.7f + v * 0.3f;   /* smooth the ADC noise */
    s_charging = board_battery_is_charging();
    const int pct = board_battery_percent(s_batt_v);
    if (pct != s_batt_pct) {
        ESP_LOGI(TAG, "battery %.2f V -> %d %%%s", s_batt_v, pct, s_charging ? ", charging" : "");
    }
    s_batt_pct = pct;
    if (ui_lock("battery icon")) {
        ui_status_battery(s_batt_pct, s_charging, BATT_ICON_BELOW);
        ui_lock_release();
    }
    s_batt_empty_reads = !s_charging && s_batt_v <= BATT_OFF_V ? s_batt_empty_reads + 1 : 0;
    if (s_batt_empty_reads >= BATT_OFF_READS) {
        battery_shutdown();
        return;
    }
    if (!s_charging && s_batt_pct <= BATT_LOW && s_pet.stage != PET_STAGE_EGG &&
        (s_last_batt_nag_us == 0 || now_us - s_last_batt_nag_us >= (int64_t)BATT_NAG_MS * 1000)) {
        s_last_batt_nag_us = now_us;
        ESP_LOGW(TAG, "battery low");
        if (power_screen_is_on() && !s_installing) {
            react_for(UI_EXPR_SLEEPY, 4000);
            toast("Battery low... charge me!");
        }
        audio_play(SFX_ALERT);   /* the warning also sounds with the screen off */
    }
}

/* Clock sync over Wi-Fi (the radio is off otherwise; owner, 2026-12-08): once at boot, then daily
 * at SYNC_HOUR; if that fails, once more 24 h after the last good sync. With no clock at all
 * (after a power cut), every hour. A failed session is not retried before the next slot. */
static void sync_tick(int64_t now_us)
{
    const net_state_t st = net_wifi_state();
    if (st == NET_NOT_SET_UP || net_wifi_busy()) {
        return;
    }
    time_t now;
    const bool valid = clock_valid(&now);
    bool due;
    if (!s_boot_sync_tried) {
        due = true;
    } else if (!valid) {
        due = now_us - s_last_try_us >= (int64_t)SYNC_NO_CLOCK_S * 1000000;
    } else {
        struct tm lt;
        localtime_r(&now, &lt);
        lt.tm_hour = SYNC_HOUR;
        lt.tm_min = lt.tm_sec = 0;
        time_t slot = mktime(&lt);           /* today's 04:00 ... */
        if (slot > now) {
            slot -= SYNC_DAY_S;              /* ... or yesterday's, if it's before 04:00 */
        }
        const time_t fallback = s_last_ok_epoch + SYNC_DAY_S;
        due = (s_last_try_epoch < slot && s_last_ok_epoch < slot) ||
              (s_last_ok_epoch > 0 && now >= fallback && s_last_try_epoch < fallback);
    }
    if (due && net_wifi_sync()) {
        s_boot_sync_tried = true;
        s_last_try_us = now_us;
        s_last_try_epoch = valid ? now : 0;
    }
}

/* Screen off and nothing going on: light sleep until the timer, a button, or (screen off by
 * itself) a touch. Returns true if it slept. */
static bool maybe_sleep(void)
{
    if (power_screen_is_on()) {
        return false;
    }
    const int64_t now_us = esp_timer_get_time();
    power_block_t block = POWER_BLOCK_COUNT;
    if (now_us < s_awake_until_us) {
        block = POWER_BLOCK_AWAKE_WINDOW;
    } else if (uxQueueMessagesWaiting(s_queue) > 0) {
        block = POWER_BLOCK_QUEUE;
    } else if (audio_is_busy()) {
        block = POWER_BLOCK_AUDIO;
    } else if (board_buttons_busy()) {
        block = POWER_BLOCK_BUTTONS;
    } else if (s_dirty_since_us >= 0) {
        block = POWER_BLOCK_SAVE;   /* a save waits SAVE_DELAY_MS: let it happen first */
    } else if (net_wifi_busy() || net_ota_busy()) {
        block = POWER_BLOCK_NET;    /* a clock sync / update check is running (~5-10 s) */
    }
    if (block != POWER_BLOCK_COUNT) {
        power_sleep_note_blocked(block);
        return false;
    }
#if !CONFIG_PET_SLEEP_ON_USB
    if (power_sleep_usb_host()) {
        power_sleep_note_blocked(POWER_BLOCK_USB);
        if (!s_usb_noted) {
            s_usb_noted = true;
            ESP_LOGI(TAG, "PC on USB: no light sleep (keeps the serial port)");
        }
        return false;
    }
    s_usb_noted = false;
#endif
    /* IMU to low-power accel only (its sample on each timer wake keeps "lying flat" working) */
    if (!input_motion_low_power() && input_motion_set_low_power(true) != ESP_OK) {
        ESP_LOGW(TAG, "IMU low power failed");
    }
    const bool on_use = s_auto_off;   /* a PWR-off only ends with a button */
    const power_wake_t w = power_sleep_light(SLEEP_MAX_MS, on_use);
    const int64_t after_us = esp_timer_get_time();
#if CONFIG_PET_SLEEP_DEBUG
    if (w != POWER_WAKE_NONE) {
        static int64_t s_sleep_start_us;
        vTaskDelay(pdMS_TO_TICKS(3000));   /* USB serial port re-attaches */
        ESP_LOGI(TAG, "woke: %s, up %lld ms, since last debug log %lld ms", power_wake_name(w),
                 (long long)(after_us / 1000), (long long)((after_us - s_sleep_start_us) / 1000));
        s_sleep_start_us = esp_timer_get_time();
    }
#else
    ESP_LOGD(TAG, "woke: %s", power_wake_name(w));
#endif
    switch (w) {
    case POWER_WAKE_NONE:
        s_awake_until_us = after_us + (int64_t)SLEEP_RETRY_MS * 1000;
        return false;
    case POWER_WAKE_TIMER:
        input_motion_poll();      /* one accel sample: lying flat keeps counting */
        break;
    case POWER_WAKE_TOUCH:
        s_touch_woke = true;
        s_awake_until_us = after_us + (int64_t)WAKE_AWAKE_MS * 1000;
        break;
    case POWER_WAKE_BUTTON:
        s_awake_until_us = after_us + (int64_t)WAKE_AWAKE_MS * 1000;
        break;
    case POWER_WAKE_CHARGER:
        ESP_LOGI(TAG, "charger connected: staying awake while charging");
        break;
    }
    return true;
}

/* Poops and low-need tags around Mochi (ui_face_set_care), redrawn only on change. Tags use the
 * mood thresholds; none for an egg or a sleeper (poops stay visible while it sleeps). */
static void care_tick(void)
{
    const bool egg = s_pet.stage == PET_STAGE_EGG;
    const int poops = egg ? 0 : s_pet.poop_count;
    unsigned needs = 0;
    if (!egg && !s_pet.is_asleep) {
        needs |= s_pet.health < PET_SICK_HEALTH_BELOW ? UI_NEED_SICK : 0;
        needs |= s_pet.hunger < PET_HUNGRY_BELOW ? UI_NEED_HUNGRY : 0;
        needs |= s_pet.energy < PET_SLEEPY_BELOW ? UI_NEED_TIRED : 0;
        needs |= s_pet.hygiene < PET_DIRTY_BELOW ? UI_NEED_DIRTY : 0;
        needs |= s_pet.happiness < PET_SAD_HAPPY_BELOW ? UI_NEED_BORED : 0;
    }
    if (poops == s_shown_poops && needs == s_shown_needs) {
        return;
    }
    if (ui_lock("care hints")) {
        ui_face_set_care(poops, needs);
        lvgl_port_unlock();
        s_shown_poops = poops;
        s_shown_needs = needs;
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
                audio_play(SFX_HATCH);
            }
        }
    }
    if (s_pet.stage == PET_STAGE_EGG && ui_lock("egg progress")) {
        const float done = (float)(s_pet.age_minutes * 60 + s_pet.pending_seconds) / (PET_EGG_MINUTES * 60);
        ui_face_set_egg_progress(done);
        lvgl_port_unlock();
    }
    sounds_of_life(now_us);
    care_tick();
    sync_tick(now_us);
    power_tick(now_us);
    battery_tick(now_us);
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
    bool slept = false;
    for (;;) {
        queued_t q;
        /* Wake for events, and often enough for reactions/saves; pet time advances in tick().
         * Screen off: shorter waits, and none right after a light sleep (back to sleep quickly). */
        const TickType_t wait = s_installing          ? pdMS_TO_TICKS(200)   /* progress bar */
                              : power_screen_is_on() ? pdMS_TO_TICKS(500)
                              : (slept ? 0 : pdMS_TO_TICKS(100));
        if (xQueueReceive(s_queue, &q, wait) == pdTRUE) {
            handle(q.ev, q.arg);
        }
        tick(); /* cheap: pet time only moves in whole seconds, minutes inside pet_update */
        ota_boot_tick();   /* a new firmware on trial confirms itself after 30 s of this loop */
        const int64_t now_us = esp_timer_get_time();
        if (s_installing) {
            update_screen_tick(now_us);
        }
        update_reminder_tick(now_us);
        static int64_t last_settings_us;
        if (now_us - last_settings_us >= 5000000) {
            last_settings_us = now_us;
            if (net_wifi_state() != NET_SETUP_MODE && settings_open()) {
                show_settings();   /* clock and Wi-Fi status stay current */
            }
        }
        if (now_us - last_log_us >= (int64_t)LOG_EVERY_MS * 1000) {
            last_log_us = now_us;
            log_stats();
            refresh_stats_if_open();
        }
        slept = maybe_sleep();
    }
}

/* Menu choice (LVGL task): becomes an action event. */
static void on_menu(ui_menu_item_t item)
{
    static const pet_event_t map[] = {
        [UI_MENU_FEED] = PET_EV_FEED, [UI_MENU_PLAY] = PET_EV_PLAY, [UI_MENU_GAME] = PET_EV_GAME_REQUEST,
        [UI_MENU_CLEAN] = PET_EV_CLEAN, [UI_MENU_MEDICINE] = PET_EV_MEDICINE,
        [UI_MENU_SLEEP] = PET_EV_SLEEP_TOGGLE, [UI_MENU_STATS] = PET_EV_SHOW_STATS,
        [UI_MENU_SETTINGS] = PET_EV_SETTINGS,
    };
    if (item < UI_MENU_CLOSED) {
        pet_service_post(map[item]);
    }
}

/* Settings screen (LVGL task): becomes an event for the pet task. */
static void on_settings(ui_settings_action_t action, int value)
{
    pet_service_post_arg(PET_EV_SETTINGS_ACTION, (int)action * 1000 + value);
}

esp_err_t pet_service_start(void)
{
    s_boot_us = esp_timer_get_time();
    s_activity_us = s_boot_us;
    s_attention_us = s_boot_us;
    s_screen_on_us = s_boot_us;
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
            s_caught_up = true;
        } else {
            ESP_LOGI(TAG, "clock not set: resuming without catch-up");
        }
    } else {
        pet_init(&s_pet, PET_NAME, esp_random());
        ESP_LOGI(TAG, "a new egg: %s", s_pet.name);
        mark_dirty();
    }

    s_queue = xQueueCreate(16, sizeof(queued_t));
    if (s_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }
    s_last_tick_us = esp_timer_get_time();
    s_last_save_us = s_last_tick_us;

    if (lvgl_port_lock(0)) {
        ui_menu_create(on_menu);
        ui_stats_create(NULL);
        ui_settings_create(on_settings);
        ui_status_create();
        ui_update_create();
        lvgl_port_unlock();
    }
    log_stats();
    /* Core 1: game logic off the UI core (PLAN.md architecture rules). */
    /* 6 kB: the settings refresh builds its texts on this stack (free space: per-minute log) */
    if (xTaskCreatePinnedToCore(pet_task, "pet", 6144, NULL, 4, &s_task, 1) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void pet_service_post_arg(pet_event_t ev, int arg)
{
    const queued_t q = { ev, arg };
    if (s_queue != NULL && xQueueSend(s_queue, &q, 0) != pdTRUE) {
        ESP_LOGW(TAG, "event queue full, dropped %d", (int)ev);
    }
}

void pet_service_post(pet_event_t ev)
{
    pet_service_post_arg(ev, 0);
}
