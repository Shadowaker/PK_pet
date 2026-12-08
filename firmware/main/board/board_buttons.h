#pragma once

#include <stdbool.h>
#include "esp_err.h"

/* BOOT, PLUS and PWR buttons (active low) via espressif/button. */
typedef enum {
    BOARD_BTN_ID_BOOT,
    BOARD_BTN_ID_PLUS,
    BOARD_BTN_ID_PWR,
    BOARD_BTN_ID_COUNT,
} board_btn_id_t;

typedef enum {
    BOARD_BTN_EV_DOWN,
    BOARD_BTN_EV_UP,
    BOARD_BTN_EV_CLICK,
    BOARD_BTN_EV_DOUBLE_CLICK,
    BOARD_BTN_EV_LONG_PRESS,
} board_btn_event_t;

/* Called from the button component's timer task: keep it short, never block,
 * never touch LVGL (post an event instead). */
typedef void (*board_btn_cb_t)(board_btn_id_t id, board_btn_event_t ev, void *ctx);

esp_err_t board_buttons_init(board_btn_cb_t cb, void *ctx);

/* A button is pressed, or the component is still deciding (click / double click / long press).
 * False once every button is idle again (the component's power-save state). Any task. */
bool board_buttons_busy(void);

const char *board_btn_name(board_btn_id_t id);
const char *board_btn_event_name(board_btn_event_t ev);
