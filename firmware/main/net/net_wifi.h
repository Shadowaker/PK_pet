#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

/* Wi-Fi, used only to set the clock (owner, 2026-12-08) and to look for updates (Phase 8b). The
 * radio is off except for short sessions: radio on, join the saved network (NVS "wifi": ssid/pass),
 * the caller syncs the clock and checks for an update when NET_CONNECTED arrives and calls
 * net_wifi_sync_done(); after SESSION_MS without that, the session ends as NET_OFFLINE.
 * No retrying beyond the session: the caller schedules the next one.
 * Setup mode opens the open network NET_SETUP_AP_SSID with a web page to enter the details.
 * The password is never logged. Needs nvs_flash_init(). */

#define NET_SETUP_AP_SSID "Mochi-Setup"
#define NET_SETUP_AP_IP   "192.168.4.1"

typedef enum {
    NET_NOT_SET_UP,     /* no network saved */
    NET_CONNECTING,     /* sync session: joining */
    NET_CONNECTED,      /* sync session: joined, clock sync running */
    NET_OFFLINE,        /* radio off; the last session failed */
    NET_SETUP_MODE,     /* our own setup network is open */
    NET_IDLE,           /* radio off; the last session synced the clock (or none yet) */
} net_state_t;

typedef void (*net_state_cb_t)(net_state_t state);   /* Wi-Fi event / timer task: keep it short */

esp_err_t net_wifi_start(net_state_cb_t cb);         /* driver ready, radio off */
net_state_t net_wifi_state(void);
void net_wifi_ssid(char *buf, size_t len);           /* saved network name ("" if none) */

/* Start a sync session; false if one runs, in setup mode, or no network is saved. */
bool net_wifi_sync(void);
void net_wifi_sync_done(void);                       /* clock synced (and update check done): radio off */
/* The running session has no time limit any more (an update download); it still ends with
 * net_wifi_sync_done(). */
void net_wifi_session_keep(void);
bool net_wifi_busy(void);                            /* session or setup mode: radio on */

/* Forgets the saved network first: after Cancel (no new one saved) the state is NET_NOT_SET_UP. */
esp_err_t net_wifi_setup_start(void);
void net_wifi_setup_stop(void);                      /* radio off, then a sync with the saved network */

/* For the setup page: networks seen when setup mode started (SSIDs, strongest first). */
int net_wifi_scan_results(char ssids[][33], int max);

/* From the setup page: save and switch to the new network (after a short delay so the page
 * response still reaches the phone). */
esp_err_t net_wifi_save(const char *ssid, const char *pass);

const char *net_state_name(net_state_t s);
