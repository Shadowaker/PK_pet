#include "pet.h"
#include "pet_tuning.h"

#include <string.h>

#define MINUTES_PER_DAY 1440

static float clamp100(float v)
{
    return v < 0.0f ? 0.0f : (v > 100.0f ? 100.0f : v);
}

static float at_least(float v, float floor)
{
    return v < floor ? floor : v;
}

bool pet_is_night(int minute_of_day)
{
    if (minute_of_day < 0) {
        return false;
    }
    return minute_of_day >= PET_NIGHT_START_MIN || minute_of_day < PET_NIGHT_END_MIN;
}

void pet_init(pet_state_t *p, const char *name, uint32_t personality_seed)
{
    memset(p, 0, sizeof(*p));
    p->version = PET_STATE_VERSION;
    p->hunger = 80.0f;
    p->happiness = 80.0f;
    p->energy = 80.0f;
    p->hygiene = 100.0f;
    p->health = 100.0f;
    p->stage = PET_STAGE_EGG;
    p->personality_seed = personality_seed;
    if (name != NULL) {
        strncpy(p->name, name, PET_NAME_LEN - 1);
    }
}

static void update_stage(pet_state_t *p)
{
    if (p->age_minutes >= PET_CHILD_MINUTES) {
        p->stage = PET_STAGE_ADULT;
    } else if (p->age_minutes >= PET_BABY_MINUTES) {
        p->stage = PET_STAGE_CHILD;
    } else if (p->age_minutes >= PET_EGG_MINUTES) {
        p->stage = PET_STAGE_BABY;
    } else {
        p->stage = PET_STAGE_EGG;
    }
}

/* One minute of pet life. The Python mirror (sim/pet_sim.py: step_minute) must match. */
static void step_minute(pet_state_t *p, int minute_of_day)
{
    p->age_minutes++;
    if (p->stage == PET_STAGE_EGG) {
        update_stage(p); /* an egg only ages */
        return;
    }

    const bool night = pet_is_night(minute_of_day);
    const float mult = p->is_asleep ? PET_SLEEP_DECAY_MULT : 1.0f;

    p->hunger -= PET_HUNGER_DECAY * mult;
    p->happiness -= PET_HAPPY_DECAY * mult;
    p->hygiene -= (PET_HYGIENE_DECAY + PET_HYGIENE_PER_POOP * (float)p->poop_count) * mult;
    if (p->is_asleep) {
        p->energy += PET_ENERGY_RECOVER;
    } else {
        p->energy -= PET_ENERGY_DECAY * (night ? PET_NIGHT_ENERGY_MULT : 1.0f);
    }

    if (!p->is_asleep) {
        p->minutes_since_poop++;
        if (p->minutes_since_poop >= PET_POOP_INTERVAL_MIN) {
            p->minutes_since_poop = 0;
            if (p->poop_count < PET_POOP_MAX) {
                p->poop_count++;
            }
        }
    }

    int critical = 0;
    critical += p->hunger < PET_CRITICAL_LEVEL;
    critical += p->hygiene < PET_CRITICAL_LEVEL;
    critical += p->energy < PET_CRITICAL_LEVEL;
    critical += p->poop_count >= PET_POOP_SICK_COUNT;
    if (critical > 0) {
        p->health -= PET_HEALTH_DECAY * (float)critical;
    } else if (p->hunger > PET_GOOD_LEVEL && p->hygiene > PET_GOOD_LEVEL) {
        p->health += PET_HEALTH_RECOVER;
    }

    p->hunger = clamp100(p->hunger);
    p->happiness = clamp100(p->happiness);
    p->energy = clamp100(p->energy);
    p->hygiene = clamp100(p->hygiene);
    p->health = clamp100(p->health);

    /* Sleep rules */
    if (!p->is_asleep && p->energy <= PET_AUTO_SLEEP_ENERGY) {
        p->is_asleep = true;
    } else if (p->is_asleep) {
        const bool rested = p->energy >= PET_WAKE_ENERGY;
        const bool morning = minute_of_day >= 0 && !night && p->energy >= PET_MORNING_WAKE_ENERGY;
        if ((rested && !night) || morning) {
            p->is_asleep = false;
        }
    }

    update_stage(p);
}

static uint32_t run(pet_state_t *p, uint32_t elapsed_s, int minute_of_day, bool catch_up)
{
    uint32_t total_s = elapsed_s + p->pending_seconds;
    const uint32_t minutes = total_s / 60;
    p->pending_seconds = (uint16_t)(total_s % 60);

    int mod = minute_of_day;
    for (uint32_t i = 0; i < minutes; i++) {
        step_minute(p, mod);
        if (catch_up) {
            p->hunger = at_least(p->hunger, PET_CATCHUP_FLOOR);
            p->happiness = at_least(p->happiness, PET_CATCHUP_FLOOR);
            p->energy = at_least(p->energy, PET_CATCHUP_FLOOR);
            p->hygiene = at_least(p->hygiene, PET_CATCHUP_FLOOR);
            p->health = at_least(p->health, PET_CATCHUP_HEALTH_FLOOR);
        }
        if (mod >= 0) {
            mod = (mod + 1) % MINUTES_PER_DAY;
        }
    }
    return minutes;
}

uint32_t pet_update(pet_state_t *p, uint32_t elapsed_s, int minute_of_day)
{
    return run(p, elapsed_s, minute_of_day, false);
}

uint32_t pet_catch_up(pet_state_t *p, int64_t now_epoch, int minute_of_day)
{
    if (p->last_update_epoch <= 0 || now_epoch <= p->last_update_epoch) {
        if (now_epoch > 0) {
            p->last_update_epoch = now_epoch;
        }
        return 0;
    }
    int64_t elapsed_s = now_epoch - p->last_update_epoch;
    const int64_t cap_s = (int64_t)PET_CATCHUP_MAX_MIN * 60;
    if (elapsed_s > cap_s) {
        elapsed_s = cap_s;
    }
    p->last_update_epoch = now_epoch;
    return run(p, (uint32_t)elapsed_s, minute_of_day, true);
}

pet_mood_t pet_mood(const pet_state_t *p, int minute_of_day)
{
    if (p->stage == PET_STAGE_EGG) {
        return PET_MOOD_EGG;
    }
    if (p->is_asleep) {
        return PET_MOOD_ASLEEP;
    }
    if (p->health < PET_SICK_HEALTH_BELOW) {
        return PET_MOOD_SICK;
    }
    if (p->hunger < PET_HUNGRY_BELOW) {
        return PET_MOOD_HUNGRY;
    }
    if (p->energy < PET_SLEEPY_BELOW || pet_is_night(minute_of_day)) {
        return PET_MOOD_SLEEPY;
    }
    if (p->happiness < PET_SAD_HAPPY_BELOW || p->hygiene < PET_DIRTY_BELOW ||
        p->poop_count >= PET_POOP_SICK_COUNT) {
        return PET_MOOD_SAD;
    }
    const float avg = (p->hunger + p->happiness + p->energy + p->hygiene + p->health) / 5.0f;
    if (avg >= PET_HAPPY_AVG_ABOVE) {
        return PET_MOOD_HAPPY;
    }
    return PET_MOOD_NEUTRAL;
}

/* ------------------------------------------------------------------ actions */

static bool awake_and_hatched(const pet_state_t *p)
{
    return p->stage != PET_STAGE_EGG && !p->is_asleep;
}

bool pet_feed(pet_state_t *p)
{
    if (!awake_and_hatched(p)) {
        return false;
    }
    if (p->hunger > PET_OVERFEED_LEVEL) {
        p->health = clamp100(p->health - PET_OVERFEED_HEALTH);
    }
    p->hunger = clamp100(p->hunger + PET_FEED_AMOUNT);
    return true;
}

bool pet_play(pet_state_t *p)
{
    if (!awake_and_hatched(p) || p->energy < PET_PLAY_MIN_ENERGY) {
        return false;
    }
    p->happiness = clamp100(p->happiness + PET_PLAY_HAPPY);
    p->energy = clamp100(p->energy - PET_PLAY_ENERGY);
    p->hunger = clamp100(p->hunger - PET_PLAY_HUNGER);
    return true;
}

bool pet_clean(pet_state_t *p)
{
    if (p->stage == PET_STAGE_EGG) {
        return false;
    }
    p->poop_count = 0;
    p->hygiene = 100.0f;
    return true;
}

bool pet_sleep(pet_state_t *p)
{
    if (!awake_and_hatched(p)) {
        return false;
    }
    p->is_asleep = true;
    return true;
}

bool pet_wake(pet_state_t *p)
{
    if (p->stage == PET_STAGE_EGG || !p->is_asleep) {
        return false;
    }
    p->is_asleep = false;
    if (p->energy < PET_WOKEN_TIRED_ENERGY) {
        p->happiness = clamp100(p->happiness - PET_WOKEN_TIRED_HAPPY);
    }
    return true;
}

bool pet_stroke(pet_state_t *p)
{
    if (!awake_and_hatched(p)) {
        return false;
    }
    p->happiness = clamp100(p->happiness + PET_STROKE_HAPPY);
    return true;
}

bool pet_medicine(pet_state_t *p)
{
    if (!awake_and_hatched(p) || p->health >= PET_MEDICINE_BELOW) {
        return false;
    }
    p->health = clamp100(p->health + PET_MEDICINE_HEALTH);
    p->happiness = clamp100(p->happiness - PET_MEDICINE_FUN);
    return true;
}

bool pet_play_game_allowed(const pet_state_t *p)
{
    return awake_and_hatched(p) && p->energy >= PET_PLAY_MIN_ENERGY;
}

bool pet_play_game(pet_state_t *p, int score)
{
    if (!pet_play_game_allowed(p)) {
        return false;
    }
    float fun = PET_GAME_HAPPY_PER_POINT * (float)(score > 0 ? score : 0);
    if (fun > PET_GAME_HAPPY_MAX) {
        fun = PET_GAME_HAPPY_MAX;
    }
    p->happiness = clamp100(p->happiness + fun);
    p->energy = clamp100(p->energy - PET_GAME_ENERGY);
    p->hunger = clamp100(p->hunger - PET_GAME_HUNGER);
    return true;
}

const char *pet_mood_name(pet_mood_t m)
{
    static const char *const names[] = { "NEUTRAL", "HAPPY", "SAD", "HUNGRY", "SLEEPY", "ASLEEP", "SICK", "EGG" };
    return (unsigned)m < sizeof(names) / sizeof(names[0]) ? names[m] : "?";
}

const char *pet_stage_name(pet_stage_t s)
{
    static const char *const names[] = { "EGG", "BABY", "CHILD", "ADULT" };
    return (unsigned)s < sizeof(names) / sizeof(names[0]) ? names[s] : "?";
}
