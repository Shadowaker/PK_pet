#pragma once

#include "esp_err.h"

/* Runs the pet: owns pet_state_t, updates it over time, applies actions, saves it to NVS,
 * drives the face, the action menu and the stats panel. Everything reaches it as events on
 * one queue (PLAN.md: event-driven core). Needs nvs_flash_init(), ui_lvgl_init() and
 * ui_face_create() first. */

typedef enum {
    /* actions (from the menu) */
    PET_EV_FEED,
    PET_EV_PLAY,
    PET_EV_CLEAN,
    PET_EV_SLEEP_TOGGLE,
    PET_EV_SHOW_STATS,
    PET_EV_NEW_EGG,        /* start over: the saved pet is replaced by a new egg */
    /* raw input (the service decides what it means) */
    PET_EV_TAP,
    PET_EV_LONG_PRESS,
    PET_EV_SWIPE_UP,
    PET_EV_SWIPE_DOWN,
    PET_EV_STROKE,
    PET_EV_BTN_PLUS,
    PET_EV_BTN_BOOT,
    PET_EV_BTN_PWR,        /* screen off (Mochi dozes off first) / on (Mochi opens its eyes) */
    PET_EV_SETTINGS,       /* "Settings" in the menu */
    PET_EV_SETTINGS_ACTION,/* arg = ui_settings_action_t * 1000 + value */
    PET_EV_NET_STATE,      /* arg = net_state_t */
    PET_EV_TIME_SYNCED,    /* the clock is set: day/night and catch-up can run */
    PET_EV_ACTIVITY,       /* the owner did something (button, movement): keeps the screen awake */
    PET_EV_SHAKE,
    PET_EV_UPSIDE_DOWN,
    PET_EV_RIGHT_SIDE_UP,
    PET_EV_ROCKING,
    PET_EV_MEDICINE,       /* "Medicine" in the menu */
    PET_EV_LYING_FLAT,     /* board lay screen-up for a while: Mochi dozes off */
    PET_EV_GAME_REQUEST,   /* "Game" in the menu */
    PET_EV_GAME_OVER,      /* arg = score */
    PET_EV_OTA,            /* arg = net_ota_state_t: an update check or install changed state */
    PET_EV_COUNT,
} pet_event_t;

esp_err_t pet_service_start(void);

/* Safe from any task or callback; never blocks (drops the event if the queue is full). */
void pet_service_post(pet_event_t ev);
void pet_service_post_arg(pet_event_t ev, int arg);
