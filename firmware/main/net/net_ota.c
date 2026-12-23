#include "net_ota.h"
#include "ota_version.h"

#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_pm.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static const char *TAG = "net_ota";

#define CHECK_URL        CONFIG_PET_OTA_REPO_URL "/releases/latest/download/version.json"
#define BIN_URL_FMT      CONFIG_PET_OTA_REPO_URL "/releases/download/v%s/monster_pet.bin"
#define MANIFEST_MAX     1024     /* version.json is ~100 bytes */
#define HTTP_TIMEOUT_MS  15000
/* GitHub answers a release download with a redirect to a signed URL of ~930 characters
 * (measured 2026-12-22): the request line for it must fit the transmit buffer (default 512). */
#define HTTP_TX_BUF      4096
#define HTTP_RX_BUF      4096
#define TASK_STACK       8192     /* internal RAM: it writes flash; TLS buffers are in PSRAM */
#define TASK_PRIO        3
#define TIME_VALID_AFTER 1735689600   /* 2025-01-01, as pet_service.c */

typedef enum { JOB_CHECK, JOB_INSTALL } job_t;

static net_ota_cb_t s_cb;
static net_ota_status_t s_st;              /* guarded by s_lock */
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static volatile bool s_busy;
static esp_pm_lock_handle_t s_pm;

/* ------------------------------------------------------------------ status */

static void set_state(net_ota_state_t st, bool final)
{
    taskENTER_CRITICAL(&s_lock);
    s_st.state = st;
    taskEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG, "%s", net_ota_state_name(st));
    if (final) {
        s_busy = false;   /* before the callback: the caller may start the next step at once */
    }
    if (s_cb != NULL) {
        s_cb(st);
    }
}

static void fail(net_ota_state_t st, const char *why)
{
    taskENTER_CRITICAL(&s_lock);
    strlcpy(s_st.error, why, sizeof(s_st.error));
    taskEXIT_CRITICAL(&s_lock);
    ESP_LOGW(TAG, "failed: %s", why);
    set_state(st, true);
}

/* Short reason for a failed connection or request, for the screen (details go to the log). */
static const char *net_error(esp_err_t err)
{
    switch (err) {
    case ESP_ERR_HTTP_CONNECT:      return "can't reach GitHub";
    case ESP_ERR_HTTP_EAGAIN:
    case ESP_ERR_TIMEOUT:           return "GitHub didn't answer";
    case ESP_ERR_HTTP_MAX_REDIRECT: return "too many redirects";
    default:                        return "the connection broke off";
    }
}

/* ------------------------------------------------------------------ check */

typedef struct {
    char data[MANIFEST_MAX];
    size_t len;
} body_t;

static esp_err_t on_http(esp_http_client_event_t *e)
{
    /* Only the final answer's body: redirects carry a little HTML of their own. */
    if (e->event_id == HTTP_EVENT_ON_DATA && esp_http_client_get_status_code(e->client) == 200) {
        body_t *b = e->user_data;
        const size_t room = sizeof(b->data) - 1 - b->len;
        const size_t n = (size_t)e->data_len < room ? (size_t)e->data_len : room;
        memcpy(b->data + b->len, e->data, n);
        b->len += n;
    }
    return ESP_OK;
}

static void do_check(void)
{
    static body_t body;   /* 1 kB: not on the task stack */
    memset(&body, 0, sizeof(body));
    const esp_http_client_config_t cfg = {
        .url = CHECK_URL,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .buffer_size = HTTP_RX_BUF,
        .buffer_size_tx = HTTP_TX_BUF,
        .max_redirection_count = 5,
        .event_handler = on_http,
        .user_data = &body,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (c == NULL) {
        fail(NET_OTA_CHECK_FAILED, "out of memory");
        return;
    }
    const int64_t t0 = esp_timer_get_time();
    const esp_err_t err = esp_http_client_perform(c);
    const int status = esp_http_client_get_status_code(c);
    esp_http_client_cleanup(c);
    ESP_LOGI(TAG, "GET version.json: %s, HTTP %d, %u bytes, %lld ms", esp_err_to_name(err), status,
             (unsigned)body.len, (long long)((esp_timer_get_time() - t0) / 1000));
    if (err != ESP_OK) {
        fail(NET_OTA_CHECK_FAILED, net_error(err));
        return;
    }
    if (status == 404) {
        set_state(NET_OTA_NONE_PUBLISHED, true);   /* no release yet: nothing to install */
        return;
    }
    if (status != 200) {
        char why[40];
        snprintf(why, sizeof(why), "GitHub answered %d", status);
        fail(NET_OTA_CHECK_FAILED, why);
        return;
    }
    ota_manifest_t m;
    const ota_manifest_result_t r = ota_manifest_parse(body.data, body.len, &m);
    if (r != OTA_MANIFEST_OK) {
        ESP_LOGW(TAG, "version.json unreadable (%d): %.*s", (int)r, (int)body.len, body.data);
        fail(NET_OTA_CHECK_FAILED, "its version.json is broken");
        return;
    }
    const char *running = esp_app_get_description()->version;
    const ota_offer_t offer = ota_offer(running, &m);
    ESP_LOGI(TAG, "latest %s%s, running %s", m.version_str, m.usb_only ? " (USB only)" : "", running);
    const time_t now = time(NULL);
    taskENTER_CRITICAL(&s_lock);
    strlcpy(s_st.latest, m.version_str, sizeof(s_st.latest));
    strlcpy(s_st.notes, m.notes, sizeof(s_st.notes));
    s_st.installable = offer == OTA_OFFER_INSTALL;
    s_st.checked = now >= TIME_VALID_AFTER ? now : 0;
    s_st.checked_us = esp_timer_get_time();
    taskEXIT_CRITICAL(&s_lock);
    set_state(offer == OTA_OFFER_INSTALL ? NET_OTA_AVAILABLE : offer == OTA_OFFER_USB_ONLY ? NET_OTA_USB_ONLY
                                                                                     : NET_OTA_UP_TO_DATE,
              true);
}

/* ------------------------------------------------------------------ install */

static void set_progress(int pct)
{
    taskENTER_CRITICAL(&s_lock);
    s_st.progress = pct;
    taskEXIT_CRITICAL(&s_lock);
}

static void do_install(void)
{
    char latest[OTA_VERSION_STR_MAX];
    taskENTER_CRITICAL(&s_lock);
    strlcpy(latest, s_st.latest, sizeof(latest));
    taskEXIT_CRITICAL(&s_lock);
    char url[160];
    snprintf(url, sizeof(url), BIN_URL_FMT, latest);
    ESP_LOGI(TAG, "installing %s from %s", latest, url);
    esp_wifi_set_ps(WIFI_PS_NONE);   /* full speed for the download; we restart afterwards */

    const esp_http_client_config_t http = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .buffer_size = HTTP_RX_BUF,
        .buffer_size_tx = HTTP_TX_BUF,
        .max_redirection_count = 5,
        .keep_alive_enable = true,
    };
    const esp_https_ota_config_t cfg = { .http_config = &http };   /* erases as it writes */
    esp_https_ota_handle_t h = NULL;
    const int64_t t0 = esp_timer_get_time();
    esp_err_t err = esp_https_ota_begin(&cfg, &h);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "begin: %s", esp_err_to_name(err));
        esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
        fail(NET_OTA_INSTALL_FAILED, err == ESP_FAIL ? "GitHub refused the download" : net_error(err));
        return;
    }
    /* The image header arrives first: is it Mochi, and the version we were told? */
    esp_app_desc_t desc;
    const esp_app_desc_t *me = esp_app_get_description();
    err = esp_https_ota_get_img_desc(h, &desc);
    const char *wrong = err != ESP_OK ? "the file is damaged"
                      : strncmp(desc.project_name, me->project_name, sizeof(desc.project_name)) != 0
                          ? "it isn't Mochi's firmware"
                      : strncmp(desc.version, latest, sizeof(desc.version)) != 0 ? "the file has another version"
                                                                                 : NULL;
    if (wrong != NULL) {
        ESP_LOGW(TAG, "image: %s (project %.32s, version %.32s)", wrong, desc.project_name, desc.version);
        esp_https_ota_abort(h);
        esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
        fail(NET_OTA_INSTALL_FAILED, wrong);
        return;
    }
    const int size = esp_https_ota_get_image_size(h);
    ESP_LOGI(TAG, "image %s, %d bytes", desc.version, size);
    while ((err = esp_https_ota_perform(h)) == ESP_ERR_HTTPS_OTA_IN_PROGRESS) {
        const int done = esp_https_ota_get_image_len_read(h);
        set_progress(size > 0 ? (int)((int64_t)done * 99 / size) : 0);   /* 100 = verified */
    }
    if (err != ESP_OK || !esp_https_ota_is_complete_data_received(h)) {
        ESP_LOGW(TAG, "download: %s after %d bytes", esp_err_to_name(err), esp_https_ota_get_image_len_read(h));
        esp_https_ota_abort(h);
        esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
        fail(NET_OTA_INSTALL_FAILED, "the download stopped");
        return;
    }
    /* Checks the image and its signature (same key as this firmware), then sets it to boot. */
    err = esp_https_ota_finish(h);
    ESP_LOGI(TAG, "finish: %s, %lld ms in all", esp_err_to_name(err), (long long)((esp_timer_get_time() - t0) / 1000));
    if (err != ESP_OK) {
        esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
        fail(NET_OTA_INSTALL_FAILED, err == ESP_ERR_OTA_VALIDATE_FAILED ? "the signature is wrong" : "it couldn't be written");
        return;
    }
    set_progress(100);
    set_state(NET_OTA_INSTALLED, true);
}

/* ------------------------------------------------------------------ task */

static void ota_task(void *arg)
{
    const job_t job = (job_t)(intptr_t)arg;
    esp_pm_lock_acquire(s_pm);   /* TLS and flash writes at full CPU speed */
    if (job == JOB_CHECK) {
        do_check();
    } else {
        do_install();
    }
    esp_pm_lock_release(s_pm);
    ESP_LOGD(TAG, "task done, stack left %u bytes", (unsigned)uxTaskGetStackHighWaterMark(NULL));
    vTaskDelete(NULL);
}

/* Busy and the new state first, then the task: its end state can never be overwritten. */
static bool start(job_t job)
{
    if (s_busy) {
        return false;
    }
    s_busy = true;
    if (job == JOB_INSTALL) {
        set_progress(-1);
    }
    set_state(job == JOB_CHECK ? NET_OTA_CHECKING : NET_OTA_INSTALLING, false);
    /* Core 1, with the network (PLAN.md architecture rules) */
    if (xTaskCreatePinnedToCore(ota_task, "ota", TASK_STACK, (void *)(intptr_t)job, TASK_PRIO, NULL, 1) != pdPASS) {
        ESP_LOGE(TAG, "no memory for the OTA task");
        fail(job == JOB_CHECK ? NET_OTA_CHECK_FAILED : NET_OTA_INSTALL_FAILED, "out of memory");
        return true;   /* started and already ended: the caller hears the end state */
    }
    return true;
}

void net_ota_init(net_ota_cb_t cb)
{
    s_cb = cb;
    s_st.progress = -1;
    ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "ota", &s_pm));
}

bool net_ota_check(void)
{
    return start(JOB_CHECK);
}

bool net_ota_install(void)
{
    bool ok;
    taskENTER_CRITICAL(&s_lock);
    ok = s_st.installable;
    taskEXIT_CRITICAL(&s_lock);
    return ok && start(JOB_INSTALL);
}

bool net_ota_busy(void)
{
    return s_busy;
}

void net_ota_status(net_ota_status_t *out)
{
    taskENTER_CRITICAL(&s_lock);
    *out = s_st;
    taskEXIT_CRITICAL(&s_lock);
}

const char *net_ota_state_name(net_ota_state_t s)
{
    switch (s) {
    case NET_OTA_IDLE:           return "not checked";
    case NET_OTA_CHECKING:       return "checking";
    case NET_OTA_UP_TO_DATE:     return "up to date";
    case NET_OTA_NONE_PUBLISHED: return "no release published";
    case NET_OTA_AVAILABLE:      return "update available";
    case NET_OTA_USB_ONLY:       return "update needs USB";
    case NET_OTA_CHECK_FAILED:   return "check failed";
    case NET_OTA_INSTALLING:     return "installing";
    case NET_OTA_INSTALL_FAILED: return "install failed";
    case NET_OTA_INSTALLED:      return "installed";
    }
    return "?";
}
