#include "net_time.h"

#include <stdlib.h>
#include <time.h>

#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "nvs.h"

static const char *TAG = "net_time";

#define VALID_AFTER 1735689600   /* 2025-01-01: earlier means "not set" */

/* POSIX TZ rules from the IANA tz database (daylight saving included). */
static const struct {
    const char *label;
    const char *posix;
} k_zones[] = {
    { "UTC", "UTC0" },
    { "London, Dublin", "GMT0BST,M3.5.0/1,M10.5.0" },
    { "Lisbon", "WET0WEST,M3.5.0/1,M10.5.0" },
    { "Central Europe (Paris, Berlin, Rome, Madrid)", "CET-1CEST,M3.5.0,M10.5.0/3" },
    { "Eastern Europe (Athens, Helsinki, Kyiv)", "EET-2EEST,M3.5.0/3,M10.5.0/4" },
    { "Istanbul, Moscow", "<+03>-3" },
    { "Dubai", "<+04>-4" },
    { "India", "IST-5:30" },
    { "China, Singapore, Perth", "<+08>-8" },
    { "Japan, Korea", "<+09>-9" },
    { "Sydney, Melbourne", "AEST-10AEDT,M10.1.0,M4.1.0/3" },
    { "Auckland", "NZST-12NZDT,M9.5.0,M4.1.0/3" },
    { "Sao Paulo", "<-03>3" },
    { "New York, Toronto", "EST5EDT,M3.2.0,M11.1.0" },
    { "Chicago, Mexico City", "CST6CDT,M3.2.0,M11.1.0" },
    { "Denver", "MST7MDT,M3.2.0,M11.1.0" },
    { "Los Angeles, Vancouver", "PST8PDT,M3.2.0,M11.1.0" },
};
#define ZONES ((int)(sizeof(k_zones) / sizeof(k_zones[0])))

static int s_zone;
static net_time_cb_t s_on_sync;
static bool s_started;

static void apply_zone(void)
{
    setenv("TZ", k_zones[s_zone].posix, 1);
    tzset();
}

static void on_sntp(struct timeval *tv)
{
    (void)tv;
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    ESP_LOGI(TAG, "clock set: %04d-%02d-%02d %02d:%02d (%s)", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday,
             lt.tm_hour, lt.tm_min, k_zones[s_zone].label);
    if (s_on_sync != NULL) {
        s_on_sync();
    }
}

void net_time_init(net_time_cb_t on_sync)
{
    s_on_sync = on_sync;
    nvs_handle_t h;
    if (nvs_open("time", NVS_READONLY, &h) == ESP_OK) {
        int32_t z;
        if (nvs_get_i32(h, "tz", &z) == ESP_OK && z >= 0 && z < ZONES) {
            s_zone = (int)z;
        }
        nvs_close(h);
    }
    apply_zone();
}

void net_time_start_sync(void)
{
    if (s_started) {
        return; /* SNTP keeps re-syncing on its own (every hour by default) */
    }
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    cfg.sync_cb = on_sntp;
    if (esp_netif_sntp_init(&cfg) == ESP_OK) {
        s_started = true;
        ESP_LOGI(TAG, "SNTP started");
    }
}

bool net_time_valid(void)
{
    return time(NULL) >= VALID_AFTER;
}

int net_time_zone_count(void)
{
    return ZONES;
}

const char *net_time_zone_label(int i)
{
    return i >= 0 && i < ZONES ? k_zones[i].label : "?";
}

int net_time_zone_get(void)
{
    return s_zone;
}

void net_time_zone_set(int i)
{
    if (i < 0 || i >= ZONES) {
        return;
    }
    s_zone = i;
    apply_zone();
    nvs_handle_t h;
    if (nvs_open("time", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_i32(h, "tz", i);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "time zone: %s", k_zones[i].label);
}
