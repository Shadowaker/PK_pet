#include "motion.h"

#include <math.h>
#include <string.h>

void motion_init(motion_det_t *m)
{
    memset(m, 0, sizeof(*m));
}

static bool all_within(const uint32_t *ts, int n, uint32_t now, uint32_t win)
{
    for (int i = 0; i < n; i++) {
        if (ts[i] == 0 || now - ts[i] > win) {
            return false;
        }
    }
    return true;
}

motion_event_t motion_feed(motion_det_t *m, const float acc[3], const float gyro[3], uint32_t t_ms)
{
    if (!m->started) {
        m->started = true;
        m->still_since_ms = t_ms;
    }
    const float amag = sqrtf(acc[0] * acc[0] + acc[1] * acc[1] + acc[2] * acc[2]);
    const float gmag = sqrtf(gyro[0] * gyro[0] + gyro[1] * gyro[1] + gyro[2] * gyro[2]);

    /* --- still -> bored (once per still period) */
    if (gmag > MOTION_STILL_DPS || fabsf(amag - 1.0f) > MOTION_STILL_G) {
        m->still_since_ms = t_ms;
        m->bored_sent = false;
    } else if (!m->bored_sent && t_ms - m->still_since_ms >= MOTION_BORED_MS) {
        m->bored_sent = true;
        return MOTION_BORED;
    }

    /* --- lying flat, screen up (once per flat period) */
    if (acc[2] > MOTION_FLAT_G) {
        if (m->flat_since_ms == 0) {
            m->flat_since_ms = t_ms ? t_ms : 1;
        } else if (!m->flat_sent && t_ms - m->flat_since_ms >= MOTION_FLAT_MS) {
            m->flat_sent = true;
            return MOTION_LYING_FLAT;
        }
    } else if (acc[2] < MOTION_FLAT_RESET_G) {
        m->flat_since_ms = 0;
        m->flat_sent = false;
    }

    /* --- shake: count separate jolts (rising edges) */
    const bool jolt = fabsf(amag - 1.0f) > MOTION_SHAKE_G;
    if (jolt && !m->in_jolt) {
        m->jolt_ms[m->jolt_i] = t_ms ? t_ms : 1;
        m->jolt_i = (m->jolt_i + 1) % MOTION_SHAKE_JOLTS;
        if (all_within(m->jolt_ms, MOTION_SHAKE_JOLTS, t_ms, MOTION_SHAKE_WIN_MS) &&
            (m->last_shake_ms == 0 || t_ms - m->last_shake_ms >= MOTION_SHAKE_COOL_MS)) {
            m->last_shake_ms = t_ms ? t_ms : 1;
            memset(m->jolt_ms, 0, sizeof(m->jolt_ms));
            m->in_jolt = jolt;
            return MOTION_SHAKE;
        }
    }
    m->in_jolt = jolt;
    const bool shaking = m->last_shake_ms != 0 && t_ms - m->last_shake_ms < MOTION_SHAKE_COOL_MS;

    /* --- upside down: screen top pointing down for a while (not while shaking) */
    if (!shaking) {
        const bool up_now = acc[1] > MOTION_UPSIDE_G;
        if (up_now && !m->upside) {
            if (m->upside_since_ms == 0) {
                m->upside_since_ms = t_ms ? t_ms : 1;
            } else if (t_ms - m->upside_since_ms >= MOTION_UPSIDE_MS) {
                m->upside = true;
                return MOTION_UPSIDE_DOWN;
            }
        } else if (!up_now) {
            m->upside_since_ms = 0;
            if (m->upside && acc[1] < MOTION_UPSIDE_G - 0.3f) { /* hysteresis */
                m->upside = false;
                return MOTION_RIGHT_SIDE_UP;
            }
        }
    }

    /* --- rocking: gentle turning that keeps changing direction */
    if (!shaking && gmag >= MOTION_ROCK_MIN_DPS && gmag <= MOTION_ROCK_MAX_DPS) {
        int axis = 0;
        for (int i = 1; i < 3; i++) {
            if (fabsf(gyro[i]) > fabsf(gyro[axis])) {
                axis = i;
            }
        }
        const int sign = (gyro[axis] > 0 ? 1 : -1) * (axis + 1);   /* axis and direction in one value */
        if (m->rock_axis_sign != 0 && sign == -m->rock_axis_sign) {
            m->turn_ms[m->turn_i] = t_ms ? t_ms : 1;
            m->turn_i = (m->turn_i + 1) % MOTION_ROCK_TURNS;
            if (all_within(m->turn_ms, MOTION_ROCK_TURNS, t_ms, MOTION_ROCK_WIN_MS) &&
                (m->last_rock_ms == 0 || t_ms - m->last_rock_ms >= MOTION_ROCK_WIN_MS)) {
                m->last_rock_ms = t_ms ? t_ms : 1;
                m->rock_axis_sign = sign;
                return MOTION_ROCKING;
            }
        }
        m->rock_axis_sign = sign;
    } else if (gmag > MOTION_ROCK_MAX_DPS) {
        m->rock_axis_sign = 0; /* too wild to be rocking */
    }

    /* --- moved: any clear turning, rate-limited (only if nothing more specific fired) */
    if (gmag > MOTION_MOVED_DPS && (m->last_moved_ms == 0 || t_ms - m->last_moved_ms >= MOTION_MOVED_GAP_MS)) {
        m->last_moved_ms = t_ms ? t_ms : 1;
        return MOTION_MOVED;
    }
    return MOTION_NONE;
}

const char *motion_event_name(motion_event_t e)
{
    static const char *const names[] = { "none", "shake", "upside-down", "right-side-up", "rocking", "bored",
                                         "lying-flat", "moved" };
    return (unsigned)e < sizeof(names) / sizeof(names[0]) ? names[e] : "?";
}
