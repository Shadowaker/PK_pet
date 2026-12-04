#include "gesture.h"
#include "unity.h"

static gesture_rec_t g;
static uint32_t now;
static int seen[GEST_STROKE + 1];

void setUp(void)
{
    gesture_init(&g);
    now = 1000;
    for (int i = 0; i <= GEST_STROKE; i++) {
        seen[i] = 0;
    }
}

void tearDown(void) {}

static void feed(bool down, int x, int y)
{
    const gesture_t r = gesture_feed(&g, down, x, y, now);
    seen[r]++;
    now += 20;
}

static void hold(int x, int y, uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += 20) {
        feed(true, x, y);
    }
}

static void idle(uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += 20) {
        feed(false, 0, 0);
    }
}

/* Straight move from (x0,y0) to (x1,y1) in `ms`. */
static void move(int x0, int y0, int x1, int y1, uint32_t ms)
{
    const int n = (int)(ms / 20);
    for (int i = 0; i <= n; i++) {
        feed(true, x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n);
    }
}

static void test_single_tap_after_timeout(void)
{
    hold(100, 100, 100);
    feed(false, 0, 0);
    TEST_ASSERT_EQUAL(0, seen[GEST_TAP]);          /* not yet: could become a double tap */
    idle(GEST_DOUBLE_GAP_MS + 60);
    TEST_ASSERT_EQUAL(1, seen[GEST_TAP]);
    TEST_ASSERT_EQUAL(0, seen[GEST_DOUBLE_TAP]);
}

static void test_double_tap(void)
{
    hold(100, 100, 80);
    idle(120);
    hold(102, 101, 80);
    feed(false, 0, 0);
    idle(400);
    TEST_ASSERT_EQUAL(1, seen[GEST_DOUBLE_TAP]);
    TEST_ASSERT_EQUAL(0, seen[GEST_TAP]);
}

static void test_slow_press_is_not_a_tap(void)
{
    hold(100, 100, GEST_TAP_MAX_MS + 100);
    idle(500);
    TEST_ASSERT_EQUAL(0, seen[GEST_TAP]);
}

static void test_long_press_once(void)
{
    hold(120, 120, GEST_LONG_MS + 500);
    feed(false, 0, 0);
    idle(500);
    TEST_ASSERT_EQUAL(1, seen[GEST_LONG_PRESS]);
    TEST_ASSERT_EQUAL(0, seen[GEST_TAP]);
}

static void test_swipes_four_ways(void)
{
    move(120, 200, 120, 60, 200);
    feed(false, 0, 0);
    move(120, 60, 120, 200, 200);
    feed(false, 0, 0);
    move(200, 120, 40, 120, 200);
    feed(false, 0, 0);
    move(40, 120, 200, 120, 200);
    feed(false, 0, 0);
    idle(400);
    TEST_ASSERT_EQUAL(1, seen[GEST_SWIPE_UP]);
    TEST_ASSERT_EQUAL(1, seen[GEST_SWIPE_DOWN]);
    TEST_ASSERT_EQUAL(1, seen[GEST_SWIPE_LEFT]);
    TEST_ASSERT_EQUAL(1, seen[GEST_SWIPE_RIGHT]);
    TEST_ASSERT_EQUAL(0, seen[GEST_TAP]);
}

static void test_slow_drag_is_not_a_swipe(void)
{
    move(120, 200, 120, 60, GEST_SWIPE_MAX_MS + 400);
    feed(false, 0, 0);
    idle(400);
    TEST_ASSERT_EQUAL(0, seen[GEST_SWIPE_UP]);
}

static void test_back_and_forth_is_a_stroke(void)
{
    /* Petting: left-right three times, slowly */
    for (int i = 0; i < 3; i++) {
        move(80, 120, 160, 120, 300);
        move(160, 120, 80, 120, 300);
    }
    feed(false, 0, 0);
    idle(400);
    TEST_ASSERT_TRUE(seen[GEST_STROKE] >= 1);
    TEST_ASSERT_EQUAL(0, seen[GEST_SWIPE_LEFT] + seen[GEST_SWIPE_RIGHT] + seen[GEST_TAP]);
}

static void test_short_wipe_back_and_forth_is_not_a_stroke(void)
{
    /* one quick rub there and back: too short to be petting */
    move(80, 120, 160, 120, 250);
    move(160, 120, 80, 120, 250);
    feed(false, 0, 0);
    idle(400);
    TEST_ASSERT_EQUAL(0, seen[GEST_STROKE]);
}

static void test_one_straight_slow_line_is_not_a_stroke(void)
{
    move(40, 120, 200, 120, 1200);
    feed(false, 0, 0);
    idle(400);
    TEST_ASSERT_EQUAL(0, seen[GEST_STROKE]);
}

static void test_jitter_while_holding_still_still_long_press(void)
{
    for (uint32_t t = 0; t < GEST_LONG_MS + 200; t += 20) {
        feed(true, 100 + (int)((t / 20) % 3), 100 - (int)((t / 20) % 2));
    }
    TEST_ASSERT_EQUAL(1, seen[GEST_LONG_PRESS]);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_single_tap_after_timeout);
    RUN_TEST(test_double_tap);
    RUN_TEST(test_slow_press_is_not_a_tap);
    RUN_TEST(test_long_press_once);
    RUN_TEST(test_swipes_four_ways);
    RUN_TEST(test_slow_drag_is_not_a_swipe);
    RUN_TEST(test_back_and_forth_is_a_stroke);
    RUN_TEST(test_short_wipe_back_and_forth_is_not_a_stroke);
    RUN_TEST(test_one_straight_slow_line_is_not_a_stroke);
    RUN_TEST(test_jitter_while_holding_still_still_long_press);
    return UNITY_END();
}
