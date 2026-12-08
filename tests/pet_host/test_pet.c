#include "pet.h"
#include "pet_tuning.h"
#include "unity.h"

#define DAY_MIN(h, m) ((h) * 60 + (m))
#define NOON DAY_MIN(12, 0)
#define ONE_MIN 60

static pet_state_t p;

void setUp(void)
{
    pet_init(&p, "Mochi", 42);
}

void tearDown(void) {}

/* A hatched, awake baby with full stats. */
static void hatch(void)
{
    pet_update(&p, PET_EGG_MINUTES * ONE_MIN, NOON);
    p.hunger = p.happiness = p.energy = p.hygiene = p.health = 100.0f;
}

static void test_new_pet_is_an_egg(void)
{
    TEST_ASSERT_EQUAL(PET_STAGE_EGG, p.stage);
    TEST_ASSERT_EQUAL(PET_STATE_VERSION, p.version);
    TEST_ASSERT_EQUAL_STRING("Mochi", p.name);
    TEST_ASSERT_EQUAL(PET_MOOD_EGG, pet_mood(&p, NOON));
}

static void test_egg_hatches_and_does_not_decay(void)
{
    const float hunger = p.hunger;
    pet_update(&p, (PET_EGG_MINUTES - 1) * ONE_MIN, NOON);
    TEST_ASSERT_EQUAL(PET_STAGE_EGG, p.stage);
    TEST_ASSERT_EQUAL_FLOAT(hunger, p.hunger);
    pet_update(&p, ONE_MIN, NOON);
    TEST_ASSERT_EQUAL(PET_STAGE_BABY, p.stage);
}

static void test_seconds_accumulate_into_minutes(void)
{
    hatch();
    TEST_ASSERT_EQUAL_UINT32(0, pet_update(&p, 30, NOON));
    TEST_ASSERT_EQUAL_FLOAT(100.0f, p.hunger);
    TEST_ASSERT_EQUAL_UINT32(1, pet_update(&p, 30, NOON));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 100.0f - PET_HUNGER_DECAY, p.hunger);
}

static void test_awake_decay_rates(void)
{
    hatch();
    pet_update(&p, 60 * ONE_MIN, NOON);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f - 60 * PET_HUNGER_DECAY, p.hunger);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f - 60 * PET_HAPPY_DECAY, p.happiness);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f - 60 * PET_ENERGY_DECAY, p.energy);
}

static void test_sleep_slows_decay_and_restores_energy(void)
{
    hatch();
    p.energy = 50.0f;
    TEST_ASSERT_TRUE(pet_sleep(&p));
    pet_update(&p, 10 * ONE_MIN, PET_MINUTE_UNKNOWN);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f - 10 * PET_HUNGER_DECAY * PET_SLEEP_DECAY_MULT, p.hunger);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f + 10 * PET_ENERGY_RECOVER, p.energy);
    TEST_ASSERT_EQUAL(PET_MOOD_ASLEEP, pet_mood(&p, NOON));
}

static void test_collapses_asleep_when_exhausted(void)
{
    hatch();
    p.energy = PET_AUTO_SLEEP_ENERGY + 0.05f;
    pet_update(&p, ONE_MIN, NOON);
    TEST_ASSERT_TRUE(p.is_asleep);
}

static void test_wakes_rested_in_daytime_but_sleeps_through_the_night(void)
{
    hatch();
    pet_sleep(&p);
    p.energy = 99.9f;
    pet_update(&p, ONE_MIN, DAY_MIN(23, 0));
    TEST_ASSERT_TRUE(p.is_asleep);              /* night: stays asleep even when rested */
    pet_update(&p, ONE_MIN, NOON);
    TEST_ASSERT_FALSE(p.is_asleep);             /* day: wakes when rested */
}

static void test_wakes_in_the_morning_if_rested_enough(void)
{
    hatch();
    pet_sleep(&p);
    p.energy = PET_MORNING_WAKE_ENERGY;
    pet_update(&p, ONE_MIN, PET_NIGHT_END_MIN - 1);  /* 06:59 -> still night */
    TEST_ASSERT_TRUE(p.is_asleep);
    pet_update(&p, ONE_MIN, PET_NIGHT_END_MIN);      /* 07:00 */
    TEST_ASSERT_FALSE(p.is_asleep);
}

static void test_night_detection(void)
{
    TEST_ASSERT_FALSE(pet_is_night(PET_MINUTE_UNKNOWN));
    TEST_ASSERT_FALSE(pet_is_night(NOON));
    TEST_ASSERT_TRUE(pet_is_night(PET_NIGHT_START_MIN));
    TEST_ASSERT_TRUE(pet_is_night(DAY_MIN(3, 0)));
    TEST_ASSERT_FALSE(pet_is_night(PET_NIGHT_END_MIN));
}

static void test_poop_interval_and_cap(void)
{
    hatch();
    pet_update(&p, (PET_POOP_INTERVAL_MIN - 1) * ONE_MIN, PET_MINUTE_UNKNOWN);
    TEST_ASSERT_EQUAL_UINT8(0, p.poop_count);
    pet_update(&p, ONE_MIN, PET_MINUTE_UNKNOWN);
    TEST_ASSERT_EQUAL_UINT8(1, p.poop_count);
    for (int i = 0; i < 10; i++) {
        p.energy = 100.0f;                       /* keep it awake */
        pet_update(&p, PET_POOP_INTERVAL_MIN * ONE_MIN, PET_MINUTE_UNKNOWN);
    }
    TEST_ASSERT_EQUAL_UINT8(PET_POOP_MAX, p.poop_count);
    TEST_ASSERT_TRUE(pet_clean(&p));
    TEST_ASSERT_EQUAL_UINT8(0, p.poop_count);
    TEST_ASSERT_EQUAL_FLOAT(100.0f, p.hygiene);
}

static void test_health_drops_when_critical_and_recovers(void)
{
    hatch();
    p.hunger = 5.0f;
    pet_update(&p, 10 * ONE_MIN, NOON);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f - 10 * PET_HEALTH_DECAY, p.health);
    p.hunger = 100.0f;
    p.health = 50.0f;
    pet_update(&p, 10 * ONE_MIN, NOON);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f + 10 * PET_HEALTH_RECOVER, p.health);
}

static void test_mood_priority(void)
{
    hatch();
    TEST_ASSERT_EQUAL(PET_MOOD_HAPPY, pet_mood(&p, NOON));
    TEST_ASSERT_EQUAL(PET_MOOD_SLEEPY, pet_mood(&p, DAY_MIN(22, 0)));   /* night */
    p.happiness = 10.0f;
    TEST_ASSERT_EQUAL(PET_MOOD_SAD, pet_mood(&p, NOON));
    p.energy = 10.0f;
    TEST_ASSERT_EQUAL(PET_MOOD_SLEEPY, pet_mood(&p, NOON));
    p.hunger = 10.0f;
    TEST_ASSERT_EQUAL(PET_MOOD_HUNGRY, pet_mood(&p, NOON));
    p.health = 10.0f;
    TEST_ASSERT_EQUAL(PET_MOOD_SICK, pet_mood(&p, NOON));
    p.is_asleep = true;
    TEST_ASSERT_EQUAL(PET_MOOD_ASLEEP, pet_mood(&p, NOON));
}

static void test_mood_values_are_the_enum(void)
{
    /* Guards against a tuning macro shadowing a pet_mood_t name (happened once). */
    hatch();
    p.hunger = 10.0f;
    TEST_ASSERT_EQUAL_STRING("HUNGRY", pet_mood_name(pet_mood(&p, NOON)));
    p.hunger = 100.0f;
    p.energy = 10.0f;
    TEST_ASSERT_EQUAL_STRING("SLEEPY", pet_mood_name(pet_mood(&p, NOON)));
    TEST_ASSERT_TRUE((int)pet_mood(&p, NOON) <= (int)PET_MOOD_EGG);
}

static void test_mood_neutral_between_happy_and_sad(void)
{
    hatch();
    p.hunger = p.happiness = p.energy = p.hygiene = p.health = 50.0f;
    TEST_ASSERT_EQUAL(PET_MOOD_NEUTRAL, pet_mood(&p, NOON));
}

static void test_actions_refused_when_asleep_or_egg(void)
{
    pet_state_t before = p;
    TEST_ASSERT_FALSE(pet_feed(&p));
    TEST_ASSERT_FALSE(pet_play(&p));
    TEST_ASSERT_FALSE(pet_sleep(&p));
    TEST_ASSERT_EQUAL_MEMORY(&before, &p, sizeof(p));
    hatch();
    pet_sleep(&p);
    TEST_ASSERT_FALSE(pet_feed(&p));
    TEST_ASSERT_FALSE(pet_stroke(&p));
    TEST_ASSERT_TRUE(pet_wake(&p));
    TEST_ASSERT_FALSE(pet_wake(&p));
}

static void test_feed_and_overfeed(void)
{
    hatch();
    p.hunger = 40.0f;
    TEST_ASSERT_TRUE(pet_feed(&p));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 40.0f + PET_FEED_AMOUNT, p.hunger);
    TEST_ASSERT_EQUAL_FLOAT(100.0f, p.health);
    p.hunger = 95.0f;
    TEST_ASSERT_TRUE(pet_feed(&p));
    TEST_ASSERT_EQUAL_FLOAT(100.0f, p.hunger);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f - PET_OVERFEED_HEALTH, p.health);
}

static void test_medicine_heals_only_when_ill(void)
{
    hatch();
    p.health = 20.0f;
    p.happiness = 50.0f;
    TEST_ASSERT_TRUE(pet_medicine(&p));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 20.0f + PET_MEDICINE_HEALTH, p.health);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f - PET_MEDICINE_FUN, p.happiness);
    TEST_ASSERT_NOT_EQUAL(PET_MOOD_SICK, pet_mood(&p, PET_MINUTE_UNKNOWN));
    p.health = PET_MEDICINE_BELOW;
    TEST_ASSERT_FALSE(pet_medicine(&p));      /* not ill: nothing changes */
    TEST_ASSERT_EQUAL_FLOAT(PET_MEDICINE_BELOW, p.health);
    p.health = 20.0f;
    p.is_asleep = true;
    TEST_ASSERT_FALSE(pet_medicine(&p));
}

static void test_play_costs_energy_and_needs_some(void)
{
    hatch();
    p.happiness = 50.0f;
    TEST_ASSERT_TRUE(pet_play(&p));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f + PET_PLAY_HAPPY, p.happiness);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f - PET_PLAY_ENERGY, p.energy);
    p.energy = PET_PLAY_MIN_ENERGY - 1.0f;
    TEST_ASSERT_FALSE(pet_play(&p));
}

static void test_game_score_gives_capped_fun(void)
{
    hatch();
    p.happiness = 10.0f;
    TEST_ASSERT_TRUE(pet_play_game(&p, 5));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 10.0f + 5 * PET_GAME_HAPPY_PER_POINT, p.happiness);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f - PET_GAME_ENERGY, p.energy);
    p.happiness = 0.0f;
    TEST_ASSERT_TRUE(pet_play_game(&p, 1000));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, PET_GAME_HAPPY_MAX, p.happiness);
    p.energy = PET_PLAY_MIN_ENERGY - 1.0f;
    TEST_ASSERT_FALSE(pet_play_game_allowed(&p));
    TEST_ASSERT_FALSE(pet_play_game(&p, 3));
}

static void test_woken_while_tired_is_grumpy(void)
{
    hatch();
    pet_sleep(&p);
    p.energy = PET_WOKEN_TIRED_ENERGY - 1.0f;
    p.happiness = 50.0f;
    pet_wake(&p);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f - PET_WOKEN_TIRED_HAPPY, p.happiness);
}

static void test_catch_up_needs_a_known_clock(void)
{
    hatch();
    TEST_ASSERT_EQUAL_UINT32(0, pet_catch_up(&p, 1000000, NOON));  /* last_update_epoch was 0 */
    TEST_ASSERT_EQUAL_INT64(1000000, p.last_update_epoch);
    TEST_ASSERT_EQUAL_FLOAT(100.0f, p.hunger);
}

static void test_catch_up_is_capped_and_floored(void)
{
    hatch();
    p.last_update_epoch = 1000000;
    const int64_t week = 7LL * 24 * 3600;
    const uint32_t applied = pet_catch_up(&p, 1000000 + week, NOON);
    TEST_ASSERT_EQUAL_UINT32(PET_CATCHUP_MAX_MIN, applied);
    TEST_ASSERT_EQUAL_INT64(1000000 + week, p.last_update_epoch);
    TEST_ASSERT_TRUE(p.hunger >= PET_CATCHUP_FLOOR);
    TEST_ASSERT_TRUE(p.hygiene >= PET_CATCHUP_FLOOR);
    TEST_ASSERT_TRUE(p.health >= PET_CATCHUP_HEALTH_FLOOR);
}

static void test_catch_up_ignores_clock_going_backwards(void)
{
    hatch();
    p.last_update_epoch = 2000000;
    TEST_ASSERT_EQUAL_UINT32(0, pet_catch_up(&p, 1000000, NOON));
    TEST_ASSERT_EQUAL_FLOAT(100.0f, p.hunger);
}

static void test_stages_follow_age(void)
{
    hatch();
    p.age_minutes = PET_BABY_MINUTES - 1;
    pet_update(&p, ONE_MIN, NOON);
    TEST_ASSERT_EQUAL(PET_STAGE_CHILD, p.stage);
    p.age_minutes = PET_CHILD_MINUTES - 1;
    pet_update(&p, ONE_MIN, NOON);
    TEST_ASSERT_EQUAL(PET_STAGE_ADULT, p.stage);
}

static void test_neglected_for_a_day_gets_sick_but_stats_stay_in_range(void)
{
    hatch();
    pet_update(&p, 24 * 60 * ONE_MIN, DAY_MIN(8, 0));
    TEST_ASSERT_TRUE(p.health < PET_SICK_HEALTH_BELOW);
    TEST_ASSERT_TRUE(p.hunger >= 0.0f && p.health >= 0.0f && p.energy <= 100.0f);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_new_pet_is_an_egg);
    RUN_TEST(test_egg_hatches_and_does_not_decay);
    RUN_TEST(test_seconds_accumulate_into_minutes);
    RUN_TEST(test_awake_decay_rates);
    RUN_TEST(test_sleep_slows_decay_and_restores_energy);
    RUN_TEST(test_collapses_asleep_when_exhausted);
    RUN_TEST(test_wakes_rested_in_daytime_but_sleeps_through_the_night);
    RUN_TEST(test_wakes_in_the_morning_if_rested_enough);
    RUN_TEST(test_night_detection);
    RUN_TEST(test_poop_interval_and_cap);
    RUN_TEST(test_health_drops_when_critical_and_recovers);
    RUN_TEST(test_mood_priority);
    RUN_TEST(test_mood_values_are_the_enum);
    RUN_TEST(test_mood_neutral_between_happy_and_sad);
    RUN_TEST(test_actions_refused_when_asleep_or_egg);
    RUN_TEST(test_feed_and_overfeed);
    RUN_TEST(test_play_costs_energy_and_needs_some);
    RUN_TEST(test_medicine_heals_only_when_ill);
    RUN_TEST(test_game_score_gives_capped_fun);
    RUN_TEST(test_woken_while_tired_is_grumpy);
    RUN_TEST(test_catch_up_needs_a_known_clock);
    RUN_TEST(test_catch_up_is_capped_and_floored);
    RUN_TEST(test_catch_up_ignores_clock_going_backwards);
    RUN_TEST(test_stages_follow_age);
    RUN_TEST(test_neglected_for_a_day_gets_sick_but_stats_stay_in_range);
    return UNITY_END();
}
