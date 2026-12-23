#pragma once

#include <stdbool.h>

/* Full-screen "Updating..." view while a new firmware is downloaded and installed (PLAN.md
 * Phase 8b). Pure LVGL; LVGL task or under the lock. It takes no input: nothing can be done while
 * the update runs. */

void ui_update_create(void);
void ui_update_show(const char *from, const char *to);   /* "0.9.0", "0.9.1"; bar empty */
void ui_update_progress(int percent, const char *line);  /* percent < 0: not started (no number) */
void ui_update_result(bool ok, const char *line);        /* done (restarting) or failed + why */
void ui_update_hide(void);
bool ui_update_is_shown(void);
