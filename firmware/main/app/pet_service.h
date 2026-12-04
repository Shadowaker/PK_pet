#pragma once

#include "esp_err.h"

/* Runs the pet: owns pet_state_t, updates it over time, applies actions, saves it to NVS,
 * and drives the face from its mood. Everything reaches it as events on one queue.
 * Needs nvs_flash_init(), ui_lvgl_init() and ui_face_create() first. */

typedef enum {
    PET_EV_FEED,
    PET_EV_PLAY,
    PET_EV_CLEAN,
    PET_EV_SLEEP_TOGGLE,
    PET_EV_STROKE,
    PET_EV_SHOW_STATS,
    PET_EV_NEW_EGG,      /* start over: the saved pet is replaced by a new egg */
} pet_event_t;

esp_err_t pet_service_start(void);

/* Safe from any task or callback; never blocks (drops the event if the queue is full). */
void pet_service_post(pet_event_t ev);
