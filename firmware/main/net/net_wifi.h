#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

/* Wi-Fi: joins the saved network (NVS "wifi": ssid/pass) and keeps reconnecting.
 * Setup mode opens the open network NET_SETUP_AP_SSID with a web page to enter the details.
 * The password is never logged. Needs nvs_flash_init(). */

#define NET_SETUP_AP_SSID "Mochi-Setup"
#define NET_SETUP_AP_IP   "192.168.4.1"

typedef enum {
    NET_NOT_SET_UP,     /* no network saved */
    NET_CONNECTING,
    NET_CONNECTED,
    NET_OFFLINE,        /* saved network not reachable: still retrying, slower */
    NET_SETUP_MODE,     /* our own setup network is open */
} net_state_t;

typedef void (*net_state_cb_t)(net_state_t state);   /* runs in the Wi-Fi event task: keep it short */

esp_err_t net_wifi_start(net_state_cb_t cb);
net_state_t net_wifi_state(void);
void net_wifi_ssid(char *buf, size_t len);           /* saved network name ("" if none) */

/* Screen off: the radio is switched off (saves power, and light sleep can't keep a connection).
 * Resume reconnects to the saved network. Ignored in setup mode. Pet task. */
void net_wifi_pause(void);
void net_wifi_resume(void);

esp_err_t net_wifi_setup_start(void);
void net_wifi_setup_stop(void);                      /* back to the saved network, if any */

/* For the setup page: networks seen when setup mode started (SSIDs, strongest first). */
int net_wifi_scan_results(char ssids[][33], int max);

/* From the setup page: save and switch to the new network (after a short delay so the page
 * response still reaches the phone). */
esp_err_t net_wifi_save(const char *ssid, const char *pass);

const char *net_state_name(net_state_t s);
