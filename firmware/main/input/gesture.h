#pragma once

/* Touch gesture recognizer: pure C (host tests in tests/pet_host/test_gesture.c).
 * Feed it the finger state every ~20 ms (also while not touching, for the double-tap timeout). */

#include <stdbool.h>
#include <stdint.h>

#define GEST_SLOP_PX         12    /* movement still counted as "not moving" */
#define GEST_TAP_MAX_MS      300   /* a tap is shorter than this */
#define GEST_DOUBLE_GAP_MS   280   /* second tap must start within this after the first ends */
#define GEST_LONG_MS         700   /* held still this long = long press */
#define GEST_SWIPE_MIN_PX    60    /* straight distance for a swipe */
#define GEST_SWIPE_MAX_MS    700   /* swipes are quick */
#define GEST_STROKE_PATH_PX  260   /* path length per stroke event (180 was too sensitive) */
#define GEST_STROKE_MIN_MS   800   /* ...and longer than this */
#define GEST_STROKE_TURNS    3     /* direction reversals needed: back-and-forth = petting */
#define GEST_TURN_PX         18    /* moving back this far from the furthest point = a reversal */

typedef enum {
    GEST_NONE,
    GEST_TAP,
    GEST_DOUBLE_TAP,
    GEST_LONG_PRESS,
    GEST_SWIPE_UP,
    GEST_SWIPE_DOWN,
    GEST_SWIPE_LEFT,
    GEST_SWIPE_RIGHT,
    GEST_STROKE,
} gesture_t;

typedef struct {
    bool down;
    uint32_t down_ms;
    int x0, y0;            /* where the finger landed */
    int lx, ly;            /* last point */
    float path;            /* path length since touch-down */
    float path_at_stroke;  /* path when the last stroke fired */
    int turns;
    int ext_x, ext_y;      /* furthest point in the current direction, per axis */
    int dir_x, dir_y;      /* -1, 0, +1 */
    bool moved;            /* left the slop circle */
    bool consumed;         /* long press or stroke already reported for this touch */
    bool tap_pending;      /* a tap waiting to see if a second one follows */
    uint32_t tap_up_ms;
} gesture_rec_t;

void gesture_init(gesture_rec_t *g);

/* One sample: finger down/up, position (when down), time. Returns the gesture recognised now. */
gesture_t gesture_feed(gesture_rec_t *g, bool pressed, int x, int y, uint32_t t_ms);

const char *gesture_name(gesture_t gst);
