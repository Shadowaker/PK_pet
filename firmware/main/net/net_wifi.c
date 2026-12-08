#include "net_wifi.h"
#include "net_portal.h"

#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"

static const char *TAG = "net_wifi";

#define MAX_SCAN          16
#define RETRY_MIN_MS      1000
#define RETRY_MAX_MS      60000
#define OFFLINE_AFTER     5          /* failed attempts before we call it offline */
#define SWITCH_DELAY_MS   2500       /* setup page -> saved network */

static net_state_cb_t s_cb;
static volatile net_state_t s_state = NET_NOT_SET_UP;
static esp_netif_t *s_sta, *s_ap;
static esp_timer_handle_t s_retry_timer, s_switch_timer;
static uint32_t s_retry_ms = RETRY_MIN_MS;
static int s_failures;
static volatile bool s_paused;
static char s_scan[MAX_SCAN][33];
static int s_scan_n;

static void set_state(net_state_t st)
{
    if (st != s_state) {
        s_state = st;
        ESP_LOGI(TAG, "state: %s", net_state_name(st));
        if (s_cb != NULL) {
            s_cb(st);
        }
    }
}

static bool load(wifi_config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    size_t l1 = sizeof(cfg->sta.ssid), l2 = sizeof(cfg->sta.password);
    const bool ok = nvs_get_str(h, "ssid", (char *)cfg->sta.ssid, &l1) == ESP_OK &&
                    nvs_get_str(h, "pass", (char *)cfg->sta.password, &l2) == ESP_OK && cfg->sta.ssid[0] != '\0';
    nvs_close(h);
    return ok;
}

void net_wifi_ssid(char *buf, size_t len)
{
    wifi_config_t cfg;
    buf[0] = '\0';
    if (load(&cfg)) {
        strlcpy(buf, (const char *)cfg.sta.ssid, len);
    }
}

static void connect_saved(void)
{
    wifi_config_t cfg;
    if (!load(&cfg)) {
        set_state(NET_NOT_SET_UP);
        return;
    }
    cfg.sta.threshold.authmode = WIFI_AUTH_OPEN;   /* accept any security the network uses */
    esp_wifi_set_config(WIFI_IF_STA, &cfg);
    if (s_state != NET_OFFLINE) {
        set_state(NET_CONNECTING);
    }
    esp_wifi_connect();
}

static void retry_cb(void *arg)
{
    (void)arg;
    if (!s_paused && s_state != NET_SETUP_MODE && s_state != NET_CONNECTED) {
        connect_saved();
    }
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (!s_paused && s_state != NET_SETUP_MODE) {
            connect_saved();
        }
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (s_paused || s_state == NET_SETUP_MODE || s_state == NET_NOT_SET_UP) {
            return;
        }
        const wifi_event_sta_disconnected_t *d = data;
        s_failures++;
        ESP_LOGW(TAG, "disconnected (reason %d), retry in %lu ms", d->reason, (unsigned long)s_retry_ms);
        if (s_failures >= OFFLINE_AFTER) {
            set_state(NET_OFFLINE);
        }
        esp_timer_start_once(s_retry_timer, (uint64_t)s_retry_ms * 1000);
        s_retry_ms = s_retry_ms * 2 > RETRY_MAX_MS ? RETRY_MAX_MS : s_retry_ms * 2;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = data;
        ESP_LOGI(TAG, "got IP " IPSTR, IP2STR(&e->ip_info.ip));
        s_failures = 0;
        s_retry_ms = RETRY_MIN_MS;
        set_state(NET_CONNECTED);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STACONNECTED) {
        ESP_LOGI(TAG, "a phone joined " NET_SETUP_AP_SSID);
    }
}

esp_err_t net_wifi_start(net_state_cb_t cb)
{
    s_cb = cb;
    ESP_ERROR_CHECK(esp_netif_init());
    esp_err_t err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    s_sta = esp_netif_create_default_wifi_sta();
    s_ap = esp_netif_create_default_wifi_ap();
    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));   /* our own NVS keys hold the details */
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));

    const esp_timer_create_args_t rt = { .callback = retry_cb, .name = "wifi_retry" };
    ESP_ERROR_CHECK(esp_timer_create(&rt, &s_retry_timer));

    wifi_config_t cfg;
    const bool saved = load(&cfg);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());   /* STA_START event -> connect if a network is saved */
    if (!saved) {
        set_state(NET_NOT_SET_UP);
        if (s_cb != NULL) {
            s_cb(NET_NOT_SET_UP);
        }
    }
    ESP_LOGI(TAG, "started (%s)", saved ? "network saved" : "not set up");
    return ESP_OK;
}

net_state_t net_wifi_state(void)
{
    return s_state;
}

void net_wifi_pause(void)
{
    if (s_paused || s_state == NET_SETUP_MODE) {
        return;
    }
    s_paused = true;
    esp_timer_stop(s_retry_timer);
    const esp_err_t err = esp_wifi_stop();
    ESP_LOGI(TAG, "paused (radio off): %s", esp_err_to_name(err));
}

void net_wifi_resume(void)
{
    if (!s_paused) {
        return;
    }
    s_paused = false;
    s_failures = 0;
    s_retry_ms = RETRY_MIN_MS;
    if (s_state == NET_CONNECTED || s_state == NET_OFFLINE) {
        set_state(NET_CONNECTING);   /* the link went down with the radio */
    }
    const esp_err_t err = esp_wifi_start();   /* STA_START event -> connect_saved() */
    ESP_LOGI(TAG, "resumed: %s", esp_err_to_name(err));
}

static void do_scan(void)
{
    s_scan_n = 0;
    const wifi_scan_config_t sc = { .show_hidden = false };
    if (esp_wifi_scan_start(&sc, true) != ESP_OK) {
        return;
    }
    uint16_t n = MAX_SCAN;
    wifi_ap_record_t *rec = calloc(MAX_SCAN, sizeof(*rec));
    if (rec == NULL) {
        return;
    }
    if (esp_wifi_scan_get_ap_records(&n, rec) == ESP_OK) {   /* sorted strongest first */
        for (int i = 0; i < n; i++) {
            if (rec[i].ssid[0] == '\0') {
                continue;
            }
            bool dup = false;
            for (int k = 0; k < s_scan_n; k++) {
                dup |= strcmp(s_scan[k], (const char *)rec[i].ssid) == 0;
            }
            if (!dup) {
                strlcpy(s_scan[s_scan_n++], (const char *)rec[i].ssid, sizeof(s_scan[0]));
            }
        }
    }
    free(rec);
    ESP_LOGI(TAG, "scan: %d networks", s_scan_n);
}

int net_wifi_scan_results(char ssids[][33], int max)
{
    const int n = s_scan_n < max ? s_scan_n : max;
    for (int i = 0; i < n; i++) {
        strlcpy(ssids[i], s_scan[i], 33);
    }
    return n;
}

esp_err_t net_wifi_setup_start(void)
{
    if (s_state == NET_SETUP_MODE) {
        return ESP_OK;
    }
    esp_timer_stop(s_retry_timer);
    set_state(NET_SETUP_MODE);
    esp_wifi_disconnect();
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    do_scan();   /* before phones join: scanning hops channels */
    wifi_config_t ap = { 0 };
    strlcpy((char *)ap.ap.ssid, NET_SETUP_AP_SSID, sizeof(ap.ap.ssid));
    ap.ap.ssid_len = strlen(NET_SETUP_AP_SSID);
    ap.ap.channel = 1;
    ap.ap.max_connection = 2;
    ap.ap.authmode = WIFI_AUTH_OPEN;   /* open: nothing secret is on it, and phones join with one tap */
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
    return net_portal_start(s_ap);
}

void net_wifi_setup_stop(void)
{
    if (s_state != NET_SETUP_MODE) {
        return;
    }
    net_portal_stop();
    esp_wifi_set_mode(WIFI_MODE_STA);
    s_failures = 0;
    s_retry_ms = RETRY_MIN_MS;
    s_state = NET_CONNECTING;   /* connect_saved() reports NOT_SET_UP if nothing is saved */
    connect_saved();
}

static void switch_cb(void *arg)
{
    (void)arg;
    net_wifi_setup_stop();
}

esp_err_t net_wifi_save(const char *ssid, const char *pass)
{
    if (ssid == NULL || ssid[0] == '\0' || strlen(ssid) > 32 || pass == NULL || strlen(pass) > 63) {
        return ESP_ERR_INVALID_ARG;
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open("wifi", NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_str(h, "ssid", ssid);
        if (err == ESP_OK) {
            err = nvs_set_str(h, "pass", pass);
        }
        if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        nvs_close(h);
    }
    if (err != ESP_OK) {
        return err;
    }
    ESP_LOGI(TAG, "saved network \"%s\"", ssid);   /* never the password */
    if (s_switch_timer == NULL) {
        const esp_timer_create_args_t a = { .callback = switch_cb, .name = "wifi_switch" };
        esp_timer_create(&a, &s_switch_timer);
    }
    esp_timer_stop(s_switch_timer);
    return esp_timer_start_once(s_switch_timer, (uint64_t)SWITCH_DELAY_MS * 1000);
}

const char *net_state_name(net_state_t s)
{
    switch (s) {
    case NET_NOT_SET_UP: return "not set up";
    case NET_CONNECTING: return "connecting";
    case NET_CONNECTED:  return "connected";
    case NET_OFFLINE:    return "offline";
    case NET_SETUP_MODE: return "setup mode";
    }
    return "?";
}
