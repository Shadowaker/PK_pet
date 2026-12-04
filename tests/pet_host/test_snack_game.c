#include "snack_game.h"
#include "unity.h"

static snack_game_t g;

void setUp(void)
{
    snack_game_start(&g, 1234);
}

void tearDown(void) {}

static unsigned run(uint32_t ms, float tilt)
{
    unsigned ev = 0;
    for (uint32_t t = 0; t < ms; t += 33) {
        ev |= snack_game_update(&g, 33, tilt);
    }
    return ev;
}

static void test_countdown_then_play(void)
{
    TEST_ASSERT_EQUAL(SG_COUNTDOWN, g.phase);
    TEST_ASSERT_EQUAL(3, snack_game_countdown(&g));
    TEST_ASSERT_TRUE(run(SG_COUNTDOWN_MS + 50, 0.0f) & SG_EV_START);
    TEST_ASSERT_EQUAL(SG_PLAYING, g.phase);
}

static void test_tilt_moves_downhill_and_stays_on_screen(void)
{
    run(SG_COUNTDOWN_MS + 50, 0.0f);
    const float x0 = g.player_x;
    run(200, 1.0f);                          /* left edge down */
    TEST_ASSERT_TRUE(g.player_x < x0);
    run(3000, 1.0f);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, g.player_x);
    run(3000, -1.0f);
    TEST_ASSERT_EQUAL_FLOAT(SG_W - SG_PLAYER_W, g.player_x);
}

static void test_deadzone(void)
{
    run(SG_COUNTDOWN_MS + 50, 0.0f);
    const float x0 = g.player_x;
    run(1000, SG_DEADZONE * 0.5f);
    TEST_ASSERT_EQUAL_FLOAT(x0, g.player_x);
}

static void test_catching_a_cookie_scores(void)
{
    run(SG_COUNTDOWN_MS + 50, 0.0f);
    for (int i = 0; i < SG_MAX_ITEMS; i++) {
        g.items[i].kind = SG_ITEM_NONE;
    }
    g.next_spawn_ms = 1000000;                       /* no new items */
    g.items[0] = (sg_item_t){ SG_ITEM_COOKIE, g.player_x + 10, SG_PLAYER_Y - 40, 100.0f };
    TEST_ASSERT_TRUE(run(600, 0.0f) & SG_EV_CAUGHT);
    TEST_ASSERT_EQUAL(1, g.score);
}

static void test_stinky_costs_a_life_and_three_end_the_game(void)
{
    run(SG_COUNTDOWN_MS + 50, 0.0f);
    g.next_spawn_ms = 1000000;
    unsigned ev = 0;
    for (int k = 0; k < SG_LIVES; k++) {
        for (int i = 0; i < SG_MAX_ITEMS; i++) {
            g.items[i].kind = SG_ITEM_NONE;
        }
        g.items[0] = (sg_item_t){ SG_ITEM_STINKY, g.player_x + 10, SG_PLAYER_Y - 30, 100.0f };
        ev |= run(500, 0.0f);
    }
    TEST_ASSERT_TRUE(ev & SG_EV_OUCH);
    TEST_ASSERT_TRUE(ev & SG_EV_OVER);
    TEST_ASSERT_EQUAL(SG_OVER, g.phase);
    TEST_ASSERT_EQUAL(0, g.lives);
}

static void test_missed_cookie_is_no_penalty(void)
{
    run(SG_COUNTDOWN_MS + 50, 0.0f);
    g.next_spawn_ms = 1000000;
    for (int i = 0; i < SG_MAX_ITEMS; i++) {
        g.items[i].kind = SG_ITEM_NONE;
    }
    g.player_x = 0.0f;
    g.items[0] = (sg_item_t){ SG_ITEM_COOKIE, 200.0f, SG_PLAYER_Y - 40, 150.0f };
    run(2000, 0.0f);
    TEST_ASSERT_EQUAL(0, g.score);
    TEST_ASSERT_EQUAL(SG_LIVES, g.lives);
    TEST_ASSERT_EQUAL(SG_ITEM_NONE, g.items[0].kind);
}

static void test_round_ends_after_time(void)
{
    run(SG_COUNTDOWN_MS + 50, 0.0f);
    g.player_x = 0.0f;
    /* Dodge everything by standing still at the edge is not guaranteed, so just give infinite lives */
    unsigned ev = 0;
    for (uint32_t t = 0; t < SG_ROUND_MS + 1000 && g.phase != SG_OVER; t += 33) {
        g.lives = SG_LIVES;
        ev |= snack_game_update(&g, 33, 0.0f);
    }
    TEST_ASSERT_TRUE(ev & SG_EV_OVER);
    TEST_ASSERT_EQUAL(0, snack_game_seconds_left(&g));
}

static void test_spawning_produces_both_kinds(void)
{
    run(SG_COUNTDOWN_MS + 50, 0.0f);
    int cookies = 0, stinky = 0;
    for (int n = 0; n < 200; n++) {
        for (int i = 0; i < SG_MAX_ITEMS; i++) {
            g.items[i].kind = SG_ITEM_NONE;
        }
        g.next_spawn_ms = g.t_ms;
        snack_game_update(&g, 1, 0.0f);
        cookies += g.items[0].kind == SG_ITEM_COOKIE;
        stinky += g.items[0].kind == SG_ITEM_STINKY;
    }
    TEST_ASSERT_TRUE(cookies > 100 && stinky > 30);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_countdown_then_play);
    RUN_TEST(test_tilt_moves_downhill_and_stays_on_screen);
    RUN_TEST(test_deadzone);
    RUN_TEST(test_catching_a_cookie_scores);
    RUN_TEST(test_stinky_costs_a_life_and_three_end_the_game);
    RUN_TEST(test_missed_cookie_is_no_penalty);
    RUN_TEST(test_round_ends_after_time);
    RUN_TEST(test_spawning_produces_both_kinds);
    return UNITY_END();
}
