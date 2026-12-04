#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Stats panel over the face (pure LVGL; LVGL task or under the lock). Tap it to close. */
typedef struct {
    const char *name;
    const char *stage;
    const char *mood;
    uint32_t age_minutes;
    int food, fun, energy, clean, health;   /* 0..100 */
    int poop;
    bool asleep;
    int battery;            /* percent, < 0 = unknown */
    bool charging;
} ui_stats_data_t;

typedef void (*ui_stats_closed_cb_t)(void);

void ui_stats_create(ui_stats_closed_cb_t on_closed);
void ui_stats_show(const ui_stats_data_t *d);   /* also refreshes values while open */
void ui_stats_hide(void);
bool ui_stats_is_open(void);
