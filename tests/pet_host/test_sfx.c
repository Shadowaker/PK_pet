#include <stdlib.h>
#include "sfx_synth.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static void test_every_sound_is_audible_not_clipped_and_short(void)
{
    for (int id = 0; id < SFX_COUNT; id++) {
        const size_t n = sfx_length((sfx_id_t)id);
        TEST_ASSERT_TRUE_MESSAGE(n > 0, sfx_name((sfx_id_t)id));
        TEST_ASSERT_TRUE_MESSAGE(n <= 2 * SFX_RATE, sfx_name((sfx_id_t)id));   /* at most 2 s */
        int16_t *buf = malloc(n * sizeof(int16_t));
        sfx_render((sfx_id_t)id, buf);
        int peak = 0;
        double energy = 0;
        for (size_t i = 0; i < n; i++) {
            const int a = abs(buf[i]);
            peak = a > peak ? a : peak;
            energy += (double)buf[i] * buf[i];
        }
        free(buf);
        TEST_ASSERT_TRUE_MESSAGE(peak > 2000, sfx_name((sfx_id_t)id));       /* audible */
        TEST_ASSERT_TRUE_MESSAGE(peak < 30000, sfx_name((sfx_id_t)id));      /* headroom */
        TEST_ASSERT_TRUE_MESSAGE(energy / (double)n > 1e5, sfx_name((sfx_id_t)id));
    }
}

static void test_starts_and_ends_quietly(void)
{
    for (int id = 0; id < SFX_COUNT; id++) {
        const size_t n = sfx_length((sfx_id_t)id);
        int16_t *buf = malloc(n * sizeof(int16_t));
        sfx_render((sfx_id_t)id, buf);
        TEST_ASSERT_TRUE_MESSAGE(abs(buf[0]) < 500, sfx_name((sfx_id_t)id));   /* no click at start */
        TEST_ASSERT_TRUE_MESSAGE(abs(buf[n - 1]) < 500, sfx_name((sfx_id_t)id)); /* nor at the end */
        free(buf);
    }
}

static void test_render_is_repeatable(void)
{
    const size_t n = sfx_length(SFX_SNORE);
    int16_t *a = malloc(n * 2), *b = malloc(n * 2);
    sfx_render(SFX_SNORE, a);
    sfx_render(SFX_SNORE, b);
    TEST_ASSERT_EQUAL_MEMORY(a, b, n * 2);
    free(a);
    free(b);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_every_sound_is_audible_not_clipped_and_short);
    RUN_TEST(test_starts_and_ends_quietly);
    RUN_TEST(test_render_is_repeatable);
    return UNITY_END();
}
