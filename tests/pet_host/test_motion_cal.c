#include "motion_cal.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static const float no_gyro[3] = { 0, 0, 0 };

/* A board whose sensor axes equal the screen axes, but with the accelerometer's z inverted. */
static void test_identity_like_mapping(void)
{
    motion_cal_t c;
    const float flat[3] = { 0.0f, 0.0f, 1.1f };      /* up = +Z */
    const float upright[3] = { 0.0f, -1.1f, 0.0f };  /* up = -Y */
    const float left[3] = { 1.1f, 0.0f, 0.0f };      /* up = +X */
    TEST_ASSERT_TRUE(motion_cal_compute(&c, flat, upright, left, no_gyro));
    TEST_ASSERT_EQUAL_INT8(0, c.axis[0]);
    TEST_ASSERT_EQUAL_INT8(1, c.axis[1]);
    TEST_ASSERT_EQUAL_INT8(2, c.axis[2]);
    TEST_ASSERT_EQUAL_INT8(1, c.sign[0]);
    TEST_ASSERT_EQUAL_INT8(1, c.sign[1]);
    TEST_ASSERT_EQUAL_INT8(1, c.sign[2]);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f / 1.1f, c.g_scale);
}

/* Rotated sensor: our board reads z = -1.1 g lying flat face up. */
static void test_rotated_sensor_maps_to_screen(void)
{
    motion_cal_t c;
    const float flat[3] = { -0.08f, 0.01f, -1.10f };
    const float upright[3] = { 1.05f, 0.05f, 0.1f };
    const float left[3] = { 0.02f, 1.08f, -0.05f };
    TEST_ASSERT_TRUE(motion_cal_compute(&c, flat, upright, left, no_gyro));
    /* Lying flat: screen Z must come out as +1 g (pointing at the viewer) */
    float s[3];
    motion_cal_accel_to_screen(&c, flat, s);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.0f, s[2]);
    /* Upright: gravity reading says screen "up" = -Y */
    motion_cal_accel_to_screen(&c, upright, s);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, -1.0f, s[1]);
    /* Left edge down: up = +X */
    motion_cal_accel_to_screen(&c, left, s);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 1.0f, s[0]);
}

static void test_same_axis_twice_is_rejected(void)
{
    motion_cal_t c;
    const float a[3] = { 0, 0, 1 };
    const float b[3] = { 0, 0, -1 };
    const float l[3] = { 1, 0, 0 };
    TEST_ASSERT_FALSE(motion_cal_compute(&c, a, b, l, no_gyro));
}

static void test_gyro_bias_removed_and_mapped(void)
{
    motion_cal_t c;
    const float flat[3] = { 0, 0, 1 }, upright[3] = { 0, -1, 0 }, left[3] = { 1, 0, 0 };
    const float rest[3] = { 7.0f, 5.0f, 0.5f };
    TEST_ASSERT_TRUE(motion_cal_compute(&c, flat, upright, left, rest));
    const float raw[3] = { 7.0f, 15.0f, 0.5f };
    float s[3];
    motion_cal_gyro_to_screen(&c, raw, s);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, s[0]);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 10.0f, s[1]);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, s[2]);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_identity_like_mapping);
    RUN_TEST(test_rotated_sensor_maps_to_screen);
    RUN_TEST(test_same_axis_twice_is_rejected);
    RUN_TEST(test_gyro_bias_removed_and_mapped);
    return UNITY_END();
}
