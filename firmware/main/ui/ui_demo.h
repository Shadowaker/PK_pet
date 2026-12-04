#pragma once

/* Phase 2 demo: tap the screen to step through the face's expressions; the name shows briefly.
 * Pure LVGL (also used by ui_sim). Call after ui_face_create(), from the LVGL task or under the lock.
 * Goes away once Phase 4 gestures drive the face. */
void ui_demo_start(void);
