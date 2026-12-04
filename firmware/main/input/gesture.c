#include "gesture.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

void gesture_init(gesture_rec_t *g)
{
    memset(g, 0, sizeof(*g));
}

/* Track back-and-forth along one axis: a reversal when we come back GEST_TURN_PX from the extreme. */
static void track_axis(int pos, int *ext, int *dir, int *turns)
{
    if (*dir == 0) {
        if (abs(pos - *ext) >= GEST_TURN_PX) {
            *dir = pos > *ext ? 1 : -1;
            *ext = pos;
        }
        return;
    }
    if ((*dir > 0 && pos > *ext) || (*dir < 0 && pos < *ext)) {
        *ext = pos; /* still going the same way */
    } else if (abs(pos - *ext) >= GEST_TURN_PX) {
        (*turns)++;
        *dir = -*dir;
        *ext = pos;
    }
}

static gesture_t on_release(gesture_rec_t *g, uint32_t t_ms)
{
    const uint32_t dur = t_ms - g->down_ms;
    if (g->consumed) {
        return GEST_NONE;
    }
    const int dx = g->lx - g->x0, dy = g->ly - g->y0;
    const int adx = abs(dx), ady = abs(dy);
    if (dur <= GEST_SWIPE_MAX_MS && (adx >= GEST_SWIPE_MIN_PX || ady >= GEST_SWIPE_MIN_PX)) {
        if (adx > ady) {
            return dx > 0 ? GEST_SWIPE_RIGHT : GEST_SWIPE_LEFT;
        }
        return dy > 0 ? GEST_SWIPE_DOWN : GEST_SWIPE_UP;
    }
    if (!g->moved && dur <= GEST_TAP_MAX_MS) {
        if (g->tap_pending && t_ms - g->tap_up_ms <= GEST_DOUBLE_GAP_MS + GEST_TAP_MAX_MS) {
            g->tap_pending = false;
            return GEST_DOUBLE_TAP;
        }
        g->tap_pending = true;
        g->tap_up_ms = t_ms;
    }
    return GEST_NONE;
}

gesture_t gesture_feed(gesture_rec_t *g, bool pressed, int x, int y, uint32_t t_ms)
{
    if (!pressed) {
        gesture_t out = GEST_NONE;
        if (g->down) {
            g->down = false;
            out = on_release(g, t_ms);
        }
        /* A lone tap is reported once the double-tap window has passed. */
        if (out == GEST_NONE && g->tap_pending && t_ms - g->tap_up_ms > GEST_DOUBLE_GAP_MS) {
            g->tap_pending = false;
            out = GEST_TAP;
        }
        return out;
    }

    if (!g->down) {
        /* touch-down */
        if (g->tap_pending && t_ms - g->tap_up_ms > GEST_DOUBLE_GAP_MS) {
            g->tap_pending = false; /* too late for a double tap: the old tap is dropped */
        }
        g->down = true;
        g->down_ms = t_ms;
        g->x0 = g->lx = g->ext_x = x;
        g->y0 = g->ly = g->ext_y = y;
        g->path = g->path_at_stroke = 0.0f;
        g->turns = 0;
        g->dir_x = g->dir_y = 0;
        g->moved = false;
        g->consumed = false;
        return GEST_NONE;
    }

    /* finger held */
    g->path += sqrtf((float)((x - g->lx) * (x - g->lx) + (y - g->ly) * (y - g->ly)));
    g->lx = x;
    g->ly = y;
    if (abs(x - g->x0) > GEST_SLOP_PX || abs(y - g->y0) > GEST_SLOP_PX) {
        g->moved = true;
    }
    track_axis(x, &g->ext_x, &g->dir_x, &g->turns);
    track_axis(y, &g->ext_y, &g->dir_y, &g->turns);

    const uint32_t held = t_ms - g->down_ms;
    if (!g->moved && !g->consumed && held >= GEST_LONG_MS) {
        g->consumed = true;
        g->tap_pending = false;
        return GEST_LONG_PRESS;
    }
    if (g->moved && held >= GEST_STROKE_MIN_MS && g->turns >= GEST_STROKE_TURNS &&
        g->path - g->path_at_stroke >= GEST_STROKE_PATH_PX) {
        g->consumed = true; /* no swipe at release */
        g->path_at_stroke = g->path;
        return GEST_STROKE;
    }
    return GEST_NONE;
}

const char *gesture_name(gesture_t gst)
{
    static const char *const names[] = { "none", "tap", "double-tap", "long-press", "swipe-up",
                                         "swipe-down", "swipe-left", "swipe-right", "stroke" };
    return (unsigned)gst < sizeof(names) / sizeof(names[0]) ? names[gst] : "?";
}
