#include <math.h>
#include "motion.h"
#include "unity.h"

#define DT (1000 / MOTION_RATE_HZ)

static motion_det_t m;
static uint32_t now;
static int seen[MOTION_MOVED + 1];

void setUp(void)
{
    motion_init(&m);
    now = 1000;
    for (int i = 0; i <= MOTION_MOVED; i++) {
        seen[i] = 0;
    }
}

void tearDown(void) {}

static void feed(float ax, float ay, float az, float gx, float gy, float gz)
{
    const float a[3] = { ax, ay, az }, g[3] = { gx, gy, gz };
    seen[motion_feed(&m, a, g, now)]++;
    now += DT;
}

/* Resting upright (screen facing the viewer, top up): "up" = -Y */
static void rest_upright(uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += DT) {
        feed(0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    }
}

static void test_shake(void)
{
    for (int i = 0; i < 4; i++) {
        feed(2.2f, -1.0f, 0.0f, 300.0f, 0.0f, 0.0f);   /* jolt */
        feed(0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f);     /* back */
        rest_upright(100);
    }
    TEST_ASSERT_EQUAL(1, seen[MOTION_SHAKE]);
}

static void test_single_bump_is_not_a_shake(void)
{
    feed(2.5f, -1.0f, 0.0f, 0, 0, 0);
    rest_upright(2000);
    TEST_ASSERT_EQUAL(0, seen[MOTION_SHAKE]);
}

static void test_upside_down_and_back(void)
{
    rest_upright(500);
    for (uint32_t t = 0; t < MOTION_UPSIDE_MS + 200; t += DT) {
        feed(0.0f, 1.0f, 0.0f, 0, 0, 0);
    }
    TEST_ASSERT_EQUAL(1, seen[MOTION_UPSIDE_DOWN]);
    rest_upright(300);
    TEST_ASSERT_EQUAL(1, seen[MOTION_RIGHT_SIDE_UP]);
}

static void test_brief_flip_is_ignored(void)
{
    for (uint32_t t = 0; t < MOTION_UPSIDE_MS / 2; t += DT) {
        feed(0.0f, 1.0f, 0.0f, 0, 0, 0);
    }
    rest_upright(500);
    TEST_ASSERT_EQUAL(0, seen[MOTION_UPSIDE_DOWN]);
}

static void test_rocking(void)
{
    /* Gentle sway around Z: 0.8 Hz, +-60 deg/s, for 5 s */
    for (uint32_t t = 0; t < 5000; t += DT) {
        const float w = 60.0f * sinf(2.0f * 3.14159f * 0.8f * (float)t / 1000.0f);
        feed(0.0f, -1.0f, 0.0f, 0.0f, 0.0f, w);
    }
    TEST_ASSERT_TRUE(seen[MOTION_ROCKING] >= 1);
    TEST_ASSERT_EQUAL(0, seen[MOTION_SHAKE]);
}

static void test_one_slow_turn_is_not_rocking(void)
{
    for (uint32_t t = 0; t < 3000; t += DT) {
        feed(0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 40.0f);
    }
    TEST_ASSERT_EQUAL(0, seen[MOTION_ROCKING]);
}

static void test_bored_after_long_stillness_once(void)
{
    rest_upright(MOTION_BORED_MS + 2000);
    TEST_ASSERT_EQUAL(1, seen[MOTION_BORED]);
    rest_upright(5000);
    TEST_ASSERT_EQUAL(1, seen[MOTION_BORED]);
    feed(0.0f, -1.0f, 0.0f, 50.0f, 0, 0);               /* picked up */
    rest_upright(MOTION_BORED_MS + 2000);
    TEST_ASSERT_EQUAL(2, seen[MOTION_BORED]);
}

/* Lying flat, screen up: "up" = +Z */
static void rest_flat(uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += DT) {
        feed(0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f);
    }
}

static void test_lying_flat_once_after_three_minutes(void)
{
    rest_flat(MOTION_FLAT_MS - 2000);
    TEST_ASSERT_EQUAL(0, seen[MOTION_LYING_FLAT]);
    rest_flat(4000);
    TEST_ASSERT_EQUAL(1, seen[MOTION_LYING_FLAT]);
    rest_flat(60000);
    TEST_ASSERT_EQUAL(1, seen[MOTION_LYING_FLAT]);           /* once per flat period */
}

static void test_picking_it_up_restarts_the_flat_count(void)
{
    rest_flat(MOTION_FLAT_MS - 10000);
    rest_upright(2000);                                      /* picked up */
    rest_flat(MOTION_FLAT_MS - 10000);
    TEST_ASSERT_EQUAL(0, seen[MOTION_LYING_FLAT]);
    rest_flat(12000);
    TEST_ASSERT_EQUAL(1, seen[MOTION_LYING_FLAT]);
}

static void test_tilted_on_a_stand_is_not_flat(void)
{
    /* propped up at ~45 degrees: Z ~ 0.7 */
    for (uint32_t t = 0; t < MOTION_FLAT_MS + 5000; t += DT) {
        feed(0.0f, -0.7f, 0.7f, 0.0f, 0.0f, 0.0f);
    }
    TEST_ASSERT_EQUAL(0, seen[MOTION_LYING_FLAT]);
}

static void test_picking_up_is_moved_rate_limited(void)
{
    rest_upright(500);
    TEST_ASSERT_EQUAL(0, seen[MOTION_MOVED]);
    for (uint32_t t = 0; t < 1500; t += DT) {          /* lifted: turning at 70 deg/s */
        feed(0.0f, -1.0f, 0.0f, 70.0f, 0.0f, 0.0f);
    }
    TEST_ASSERT_EQUAL(2, seen[MOTION_MOVED]);           /* at 0 s and 1 s */
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_shake);
    RUN_TEST(test_single_bump_is_not_a_shake);
    RUN_TEST(test_upside_down_and_back);
    RUN_TEST(test_brief_flip_is_ignored);
    RUN_TEST(test_rocking);
    RUN_TEST(test_one_slow_turn_is_not_rocking);
    RUN_TEST(test_bored_after_long_stillness_once);
    RUN_TEST(test_lying_flat_once_after_three_minutes);
    RUN_TEST(test_picking_it_up_restarts_the_flat_count);
    RUN_TEST(test_tilted_on_a_stand_is_not_flat);
    RUN_TEST(test_picking_up_is_moved_rate_limited);
    return UNITY_END();
}
