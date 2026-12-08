#pragma once

/* The pet's brain: pure C, no ESP-IDF includes (host unit tests in tests/pet_host,
 * Python mirror in sim/pet_sim.py). It takes elapsed time and actions, and returns state.
 *
 * Stats are 0..100, higher = better ("hunger" 100 = full, 0 = starving).
 * Time moves in whole minutes; pet_update() keeps leftover seconds for the next call. */

#include <stdbool.h>
#include <stdint.h>

#define PET_STATE_VERSION 1   /* bump when pet_state_t changes (saved in flash) */
#define PET_NAME_LEN      16
#define PET_MINUTE_UNKNOWN (-1)

typedef enum {
    PET_STAGE_EGG,
    PET_STAGE_BABY,
    PET_STAGE_CHILD,
    PET_STAGE_ADULT,
} pet_stage_t;

typedef enum {
    PET_MOOD_NEUTRAL,
    PET_MOOD_HAPPY,
    PET_MOOD_SAD,
    PET_MOOD_HUNGRY,
    PET_MOOD_SLEEPY,
    PET_MOOD_ASLEEP,
    PET_MOOD_SICK,
    PET_MOOD_EGG,
} pet_mood_t;

typedef struct {
    uint16_t version;            /* PET_STATE_VERSION */
    float hunger;
    float happiness;
    float energy;
    float hygiene;
    float health;
    uint32_t age_minutes;
    uint8_t stage;               /* pet_stage_t */
    bool is_asleep;
    uint8_t poop_count;
    uint16_t minutes_since_poop; /* awake minutes */
    uint16_t pending_seconds;    /* seconds not yet turned into a minute step */
    int64_t last_update_epoch;   /* UTC seconds of the last update; 0 = unknown (no clock yet) */
    uint32_t personality_seed;
    char name[PET_NAME_LEN];
} pet_state_t;

/* A new egg. */
void pet_init(pet_state_t *p, const char *name, uint32_t personality_seed);

/* Advance by `elapsed_s` seconds. `minute_of_day` is the local time (0..1439) at the start of
 * the interval, or PET_MINUTE_UNKNOWN when the clock isn't set (day/night rules then off).
 * Returns the number of whole minutes simulated. */
uint32_t pet_update(pet_state_t *p, uint32_t elapsed_s, int minute_of_day);

/* After a reboot: apply the real time passed since last_update_epoch (at most
 * PET_CATCHUP_MAX_MIN minutes, stats kept above the catch-up floors so the pet never wastes
 * away while switched off). `minute_of_day` = local time at last_update_epoch, or unknown.
 * Does nothing if last_update_epoch is 0 or not in the past. Sets last_update_epoch = now.
 * Returns minutes applied. */
uint32_t pet_catch_up(pet_state_t *p, int64_t now_epoch, int minute_of_day);

/* Mood derived from the stats (not stored). `minute_of_day` may be unknown. */
pet_mood_t pet_mood(const pet_state_t *p, int minute_of_day);

bool pet_is_night(int minute_of_day);

/* Actions: return false when refused (asleep, egg, too tired...), state unchanged. */
bool pet_feed(pet_state_t *p);
bool pet_play(pet_state_t *p);
bool pet_clean(pet_state_t *p);
bool pet_sleep(pet_state_t *p);
bool pet_wake(pet_state_t *p);
bool pet_stroke(pet_state_t *p);
bool pet_medicine(pet_state_t *p);   /* refused when health >= PET_MEDICINE_BELOW */

/* Mini-game result: fun from the score, costs energy and food. Refused like pet_play().
 * Check pet_play_game_allowed() before starting a game. */
bool pet_play_game_allowed(const pet_state_t *p);
bool pet_play_game(pet_state_t *p, int score);

const char *pet_mood_name(pet_mood_t m);
const char *pet_stage_name(pet_stage_t s);
