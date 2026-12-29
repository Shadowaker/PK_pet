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
#define SESSION_MS        45000      /* one session: connect, clock + update check, then the radio goes off */
#define RETRY_MS          3000       /* reconnect inside a session */
#define SWITCH_DELAY_MS   2500       /* setup page -> saved network */

static net_state_cb_t s_cb;
static volatile net_state_t s_state = NET_NOT_SET_UP;
static esp_netif_t *s_sta, *s_ap;
static esp_timer_handle_t s_retry_timer, s_session_timer, s_switch_timer;
static volatile bool s_session;     /* a sync session is running (radio on) */
static bool s_radio_on;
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

static void radio(bool on)
{
    if (on == s_radio_on) {
        return;
    }
    const esp_err_t err = on ? esp_wifi_start() : esp_wifi_stop();
    s_radio_on = on && err == ESP_OK;
    ESP_LOGI(TAG, "radio %s: %s", on ? "on" : "off", esp_err_to_name(err));
}

static void connect_saved(void)
{
    wifi_config_t cfg;
    if (!load(&cfg)) {
        return;
    }
    cfg.sta.threshold.authmode = WIFI_AUTH_OPEN;   /* accept any security the network uses */
    esp_wifi_set_config(WIFI_IF_STA, &cfg);
    esp_wifi_connect();
}

/* End of a session: radio off; ok = the clock was synced. */
static void session_end(bool ok)
{
    if (!s_session) {
        return;
    }
    s_session = false;
    esp_timer_stop(s_retry_timer);
    esp_timer_stop(s_session_timer);
    radio(false);
    set_state(ok ? NET_IDLE : NET_OFFLINE);
}

static void retry_cb(void *arg)
{
    (void)arg;
    if (s_session && s_state == NET_CONNECTING) {
        connect_saved();
    }
}

static void session_timeout_cb(void *arg)
{
    (void)arg;
    ESP_LOGW(TAG, "sync session timed out");
    session_end(false);
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (s_session) {
            connect_saved();
        }
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (!s_session) {
            return;   /* radio switched off, or setup mode */
        }
        const wifi_event_sta_disconnected_t *d = data;
        ESP_LOGW(TAG, "disconnected (reason %d), retry in %d ms", d->reason, RETRY_MS);
        set_state(NET_CONNECTING);
        esp_timer_stop(s_retry_timer);
        esp_timer_start_once(s_retry_timer, (uint64_t)RETRY_MS * 1000);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = data;
        ESP_LOGI(TAG, "got IP " IPSTR, IP2STR(&e->ip_info.ip));
        if (s_session) {
            set_state(NET_CONNECTED);   /* -> the pet service starts the clock sync */
        }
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
    const esp_timer_create_args_t st = { .callback = session_timeout_cb, .name = "wifi_session" };
    ESP_ERROR_CHECK(esp_timer_create(&st, &s_session_timer));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));

    wifi_config_t cfg;
    const bool saved = load(&cfg);
    s_state = saved ? NET_IDLE : NET_NOT_SET_UP;
    ESP_LOGI(TAG, "ready, radio off (%s)", saved ? "network saved" : "not set up");
    if (s_cb != NULL) {
        s_cb(s_state);
    }
    return ESP_OK;
}

net_state_t net_wifi_state(void)
{
    return s_state;
}

bool net_wifi_sync(void)
{
    wifi_config_t cfg;
    if (s_session || s_state == NET_SETUP_MODE || !load(&cfg)) {
        return false;
    }
    s_session = true;
    ESP_LOGI(TAG, "sync session: %s", (const char *)cfg.sta.ssid);
    set_state(NET_CONNECTING);
    esp_timer_start_once(s_session_timer, (uint64_t)SESSION_MS * 1000);
    if (s_radio_on) {
        connect_saved();
    } else {
        radio(true);   /* STA_START event -> connect_saved() */
    }
    return true;
}

void net_wifi_sync_done(void)
{
    session_end(true);
}

void net_wifi_session_keep(void)
{
    if (s_session) {
        esp_timer_stop(s_session_timer);
        ESP_LOGI(TAG, "session kept open (update download)");
    }
}

bool net_wifi_busy(void)
{
    return s_session || s_state == NET_SETUP_MODE;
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

/* Erase the saved network (NVS "wifi"): no session tries it any more. */
static void forget(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open("wifi", NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_erase_all(h);
        if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        nvs_close(h);
    }
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "saved network forgotten");
    } else {
        ESP_LOGE(TAG, "forget network: %s", esp_err_to_name(err));
    }
}

esp_err_t net_wifi_setup_start(void)
{
    if (s_state == NET_SETUP_MODE) {
        return ESP_OK;
    }
    if (s_session) {
        s_session = false;              /* abandon a running sync: the radio stays on */
        esp_timer_stop(s_retry_timer);
        esp_timer_stop(s_session_timer);
        esp_wifi_disconnect();
    }
    forget();   /* owner, 2026-12-29: a network that is gone isn't tried again after Cancel */
    set_state(NET_SETUP_MODE);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    radio(true);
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
    radio(false);
    esp_wifi_set_mode(WIFI_MODE_STA);
    wifi_config_t cfg;
    s_state = load(&cfg) ? NET_IDLE : NET_NOT_SET_UP;
    if (s_cb != NULL) {
        s_cb(s_state);
    }
    net_wifi_sync();   /* a (new) network saved: set the clock now */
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
    case NET_IDLE:       return "idle (radio off)";
    case NET_SETUP_MODE: return "setup mode";
    }
    return "?";
}
