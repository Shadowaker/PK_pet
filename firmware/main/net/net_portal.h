#pragma once

#include "esp_err.h"
#include "esp_netif.h"

/* Wi-Fi setup web page + captive-portal DNS on the setup access point. */
esp_err_t net_portal_start(esp_netif_t *ap_netif);
void net_portal_stop(void);
