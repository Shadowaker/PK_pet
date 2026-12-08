#pragma once

/* Every balancing number of the pet in one place.
 * sim/pet_sim.py reads this file directly (each "#define PET_..." line with a plain number),
 * so the simulator always uses the same values. Keep one value per line, no expressions.
 *
 * All stats are 0..100, higher = better ("hunger" 100 = full, 0 = starving).
 * Rates are per minute of pet time. */

/* --- decay while awake (points per minute) */
#define PET_HUNGER_DECAY            0.14f   /* full -> hungry (25) in ~9 h: about 4 meals a day */
#define PET_HAPPY_DECAY             0.08f   /* full -> sad (30) in ~14 h: 3-4 plays a day */
#define PET_ENERGY_DECAY            0.075f  /* 07:00 full -> tired (25) around 21:00-22:00 with some play */
#define PET_HYGIENE_DECAY           0.06f
#define PET_HYGIENE_PER_POOP        0.15f   /* extra hygiene loss per poop on the floor (slower asleep) */

/* --- asleep: other stats decay slower, energy recovers */
#define PET_SLEEP_DECAY_MULT        0.30f
#define PET_ENERGY_RECOVER          0.50f   /* empty -> full in ~3.5 h */
#define PET_NIGHT_ENERGY_MULT       2.00f   /* awake at night: tires twice as fast */

/* --- poop */
#define PET_POOP_INTERVAL_MIN       240     /* awake minutes between poops: ~4 a day */
#define PET_POOP_MAX                3

/* --- health */
#define PET_CRITICAL_LEVEL          20.0f   /* a stat below this hurts health */
#define PET_GOOD_LEVEL              50.0f   /* hunger and hygiene above this let health recover */
#define PET_POOP_SICK_COUNT         2       /* this many poops hurt health too */
#define PET_HEALTH_DECAY            0.10f   /* per critical condition, per minute */
#define PET_HEALTH_RECOVER          0.05f

/* --- sleep rules */
#define PET_AUTO_SLEEP_ENERGY       10.0f   /* collapses asleep at this energy */
#define PET_WAKE_ENERGY             100.0f  /* wakes on its own when rested (daytime) */
#define PET_MORNING_WAKE_ENERGY     60.0f   /* at/after wake-up time, wakes if at least this rested */
#define PET_NIGHT_START_MIN         1260    /* 21:00, minute of day */
#define PET_NIGHT_END_MIN           420     /* 07:00 */

/* --- life stages (age in minutes) */
#define PET_EGG_MINUTES             2
#define PET_BABY_MINUTES            1440    /* baby until 1 day old */
#define PET_CHILD_MINUTES           4320    /* child until 3 days old, then adult */

/* --- actions */
#define PET_FEED_AMOUNT             40.0f
#define PET_OVERFEED_LEVEL          90.0f   /* feeding above this is too much */
#define PET_OVERFEED_HEALTH         3.0f
#define PET_PLAY_HAPPY              25.0f
#define PET_PLAY_ENERGY             5.0f
#define PET_PLAY_HUNGER             5.0f
#define PET_PLAY_MIN_ENERGY         15.0f   /* too tired to play below this */
#define PET_STROKE_HAPPY            3.0f
#define PET_GAME_HAPPY_PER_POINT    2.0f    /* mini-game: fun per point scored ... */
#define PET_GAME_HAPPY_MAX          40.0f   /* ... up to this much */
#define PET_GAME_ENERGY             8.0f
#define PET_GAME_HUNGER             6.0f
#define PET_MEDICINE_HEALTH         30.0f   /* one dose: sick (<30) -> fine */
#define PET_MEDICINE_BELOW          80.0f   /* refused when health is at/above this: not ill */
#define PET_MEDICINE_FUN            5.0f    /* it tastes bad */
#define PET_WOKEN_TIRED_ENERGY      30.0f   /* woken up below this energy -> grumpy */
#define PET_WOKEN_TIRED_HAPPY       10.0f

/* --- mood thresholds (names must not clash with the pet_mood_t values in pet.h) */
#define PET_SICK_HEALTH_BELOW        30.0f
#define PET_HUNGRY_BELOW             25.0f
#define PET_SLEEPY_BELOW             25.0f
#define PET_SAD_HAPPY_BELOW          30.0f
#define PET_DIRTY_BELOW              25.0f
#define PET_HAPPY_AVG_ABOVE          75.0f

/* --- catch-up after being switched off (only when the real time is known) */
#define PET_CATCHUP_MAX_MIN         720     /* at most 12 h are applied */
#define PET_CATCHUP_FLOOR           15.0f   /* stats never drop below this during catch-up */
#define PET_CATCHUP_HEALTH_FLOOR    30.0f
