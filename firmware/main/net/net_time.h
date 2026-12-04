#pragma once

#include <stdbool.h>
#include "esp_err.h"

/* Clock from the internet (SNTP) plus the time zone (NVS "time"/"tz", index into a fixed list).
 * The ESP32-S3's RTC timer keeps the time across resets and sleep, but not a power cut. */

typedef void (*net_time_cb_t)(void);   /* first successful sync (SNTP task: keep it short) */

void net_time_init(net_time_cb_t on_sync);   /* applies the saved time zone */
void net_time_start_sync(void);              /* call when Wi-Fi is connected */
bool net_time_valid(void);

int net_time_zone_count(void);
const char *net_time_zone_label(int i);
int net_time_zone_get(void);
void net_time_zone_set(int i);               /* saved, applied at once */
