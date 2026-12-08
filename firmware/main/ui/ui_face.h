#pragma once

#include <stdbool.h>

/* The pet's face, drawn only from LVGL shapes (no bitmaps) so it scales and animates freely.
 * Pure LVGL: no ESP-IDF includes, so it also builds in ui_sim/ on the desktop.
 * Call from the LVGL task (or with the LVGL lock held). */

#include <stdint.h>
#include "lvgl.h"

typedef enum {
    UI_EXPR_NEUTRAL,
    UI_EXPR_HAPPY,
    UI_EXPR_SAD,
    UI_EXPR_HUNGRY,
    UI_EXPR_SLEEPY,
    UI_EXPR_ASLEEP,
    UI_EXPR_ANGRY,
    UI_EXPR_DIZZY,
    UI_EXPR_SURPRISED,
    UI_EXPR_LOVE,
    UI_EXPR_SICK,
    UI_EXPR_TALKING,
    UI_EXPR_LISTENING,
    UI_EXPR_EGG,         /* not a face: an unhatched egg that wobbles and cracks */
    UI_EXPR_COUNT,
} ui_expr_t;

/* Seed for the idle randomness. The simulator uses a fixed seed (repeatable screenshots);
 * the firmware passes a hardware random number. Call before ui_face_create(). */
void ui_face_seed(uint32_t seed);

/* Slow = half the frame rate (screen dimmed, nobody looking closely): saves CPU time. The
 * animations are time-based, so they keep their speed and just get fewer frames. */
void ui_face_set_slow(bool slow);

/* Care hints around Mochi: 0..3 poops in the bottom corners, and up to 3 tags at the top-left
 * for low needs (most urgent first, in this order). Hidden while an egg (pass 0, 0). */
typedef enum {
    UI_NEED_SICK   = 1 << 0,
    UI_NEED_HUNGRY = 1 << 1,
    UI_NEED_TIRED  = 1 << 2,
    UI_NEED_DIRTY  = 1 << 3,
    UI_NEED_BORED  = 1 << 4,
} ui_need_t;
void ui_face_set_care(int poops, unsigned needs);

/* Build the face on `parent` (normally the active screen, 240x240) in NEUTRAL and start the
 * idle animations (blinks, looking around, breathing). */
void ui_face_create(lv_obj_t *parent);

/* Blend to a new expression (about 300 ms). */
void ui_face_set_expression(ui_expr_t expr);
/* Same with a chosen blend time (e.g. slow eye closing before the screen goes dark). */
void ui_face_set_expression_ms(ui_expr_t expr, uint32_t blend_ms);
ui_expr_t ui_face_get_expression(void);

const char *ui_face_expr_name(ui_expr_t expr);

/* How far the egg is towards hatching, 0..1 (cracks appear from 0.5). Only shows in UI_EXPR_EGG. */
void ui_face_set_egg_progress(float progress);
