#pragma once

#include <stdbool.h>

/* Small status icons in the face's top-right corner (pure LVGL; LVGL task or under the lock). */
void ui_status_create(void);

/* Battery: icon + percent when running on battery (red at/below `low`), charge symbol while
 * charging. percent < 0 = unknown (hidden). */
void ui_status_battery(int percent, bool charging, int low);
