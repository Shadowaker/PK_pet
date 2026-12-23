#pragma once

#include <stdbool.h>

/* Start-up side of over-the-air updates (PLAN.md Phase 8b).
 * With ESP-IDF app rollback, a firmware installed over the air starts "on trial": it must confirm
 * itself, or the bootloader goes back to the previous firmware at the next reset. This firmware
 * confirms itself once everything started and the pet task has run for 30 s. */

/* Call at the end of app_main, once every init succeeded: logs version, slot and trial state. */
void ota_boot_init(void);

/* Call from the pet task loop: confirms a firmware on trial once it has run long enough. */
void ota_boot_tick(void);

/* After ota_boot_init: true if this start is the first run of a firmware installed over the air
 * (stays true for the whole run). */
bool ota_boot_just_updated(void);

/* After ota_boot_init: the version of an update that didn't confirm itself and was rolled back
 * ("" if none). Offering it again would likely fail the same way. */
const char *ota_boot_rolled_back(void);
