#pragma once

/* Motion events from the IMU: pure C (host tests in tests/pet_host/test_motion.c).
 * Feed screen-frame samples (see motion_cal.h: +X right, +Y down, +Z towards the viewer;
 * accel in g with ~1 g pointing UP at rest, gyro in deg/s with the offset removed). */

#include <stdbool.h>
#include <stdint.h>

#define MOTION_RATE_HZ        50
#define MOTION_SHAKE_G        0.8f    /* |accel| further than this from 1 g = a jolt */
#define MOTION_SHAKE_JOLTS    3       /* jolts within the window = shake */
#define MOTION_SHAKE_WIN_MS   1000
#define MOTION_SHAKE_COOL_MS  2000
#define MOTION_UPSIDE_G       0.7f    /* screen top pointing down: accel Y above this */
#define MOTION_UPSIDE_MS      800
#define MOTION_ROCK_MIN_DPS   45.0f   /* 15 and 30 fired while just holding the board (owner tests) */
#define MOTION_ROCK_MAX_DPS   150.0f
#define MOTION_ROCK_TURNS     5       /* direction reversals within the window */
#define MOTION_ROCK_WIN_MS    4000
#define MOTION_STILL_DPS      3.0f
#define MOTION_STILL_G        0.05f
#define MOTION_BORED_MS       (10u * 60u * 1000u)
#define MOTION_FLAT_G         0.8f    /* screen facing up: accel Z above this ... */
#define MOTION_FLAT_RESET_G   0.6f    /* ... until it drops below this (hysteresis) */
#define MOTION_FLAT_MS        (3u * 60u * 1000u)
#define MOTION_MOVED_DPS      40.0f   /* turning faster than this = being picked up / carried */
#define MOTION_MOVED_GAP_MS   1000    /* at most one "moved" event per second */

typedef enum {
    MOTION_NONE,
    MOTION_SHAKE,
    MOTION_UPSIDE_DOWN,
    MOTION_RIGHT_SIDE_UP,
    MOTION_ROCKING,
    MOTION_BORED,
    MOTION_LYING_FLAT,      /* screen up, without a break, for MOTION_FLAT_MS (once per period) */
    MOTION_MOVED,           /* picked up or carried (for waking the screen; lowest priority) */
} motion_event_t;

typedef struct {
    uint32_t jolt_ms[MOTION_SHAKE_JOLTS];
    int jolt_i;
    bool in_jolt;
    uint32_t last_shake_ms;
    bool upside;
    uint32_t upside_since_ms;
    int rock_axis_sign;             /* sign of the main rotation, 0 = none yet */
    uint32_t turn_ms[MOTION_ROCK_TURNS];
    int turn_i;
    uint32_t last_rock_ms;
    uint32_t still_since_ms;
    bool bored_sent;
    uint32_t flat_since_ms;         /* 0 = not lying flat */
    bool flat_sent;
    uint32_t last_moved_ms;
    bool started;
} motion_det_t;

void motion_init(motion_det_t *m);

/* One sample. Returns the event recognised now (at most one per sample). */
motion_event_t motion_feed(motion_det_t *m, const float acc[3], const float gyro[3], uint32_t t_ms);

const char *motion_event_name(motion_event_t e);
