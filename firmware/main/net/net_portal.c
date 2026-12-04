#include "net_portal.h"
#include "net_time.h"
#include "net_wifi.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dns_server.h"
#include "esp_http_server.h"
#include "esp_log.h"

static const char *TAG = "net_portal";

#define PAGE_MAX  8192
#define FORM_MAX  512

static httpd_handle_t s_http;
static dns_server_handle_t s_dns;

/* ------------------------------------------------------------------ helpers */

/* Appends `s` HTML-escaped (network names come from the air: never trust them). */
static void put_escaped(char *buf, size_t cap, size_t *o, const char *s)
{
    for (; *s != '\0' && *o + 7 < cap; s++) {
        const char *rep = NULL;
        switch (*s) {
        case '&': rep = "&amp;"; break;
        case '<': rep = "&lt;"; break;
        case '>': rep = "&gt;"; break;
        case '"': rep = "&quot;"; break;
        case '\'': rep = "&#39;"; break;
        }
        if (rep != NULL) {
            *o += (size_t)snprintf(buf + *o, cap - *o, "%s", rep);
        } else {
            buf[(*o)++] = *s;
        }
    }
    buf[*o] = '\0';
}

static void put(char *buf, size_t cap, size_t *o, const char *s)
{
    const int n = snprintf(buf + *o, cap - *o, "%s", s);
    if (n > 0) {
        *o = *o + (size_t)n < cap ? *o + (size_t)n : cap - 1;
    }
}

/* Form field from an x-www-form-urlencoded body, URL-decoded. Returns false if missing/too long. */
static bool form_field(const char *body, const char *key, char *out, size_t cap)
{
    const size_t kl = strlen(key);
    for (const char *p = body; p != NULL && *p != '\0'; p = strchr(p, '&') ? strchr(p, '&') + 1 : NULL) {
        if (strncmp(p, key, kl) != 0 || p[kl] != '=') {
            continue;
        }
        size_t o = 0;
        for (const char *v = p + kl + 1; *v != '\0' && *v != '&'; v++) {
            if (o + 1 >= cap) {
                return false;
            }
            if (*v == '+') {
                out[o++] = ' ';
            } else if (*v == '%' && isxdigit((unsigned char)v[1]) && isxdigit((unsigned char)v[2])) {
                const char hex[3] = { v[1], v[2], '\0' };
                out[o++] = (char)strtol(hex, NULL, 16);
                v += 2;
            } else {
                out[o++] = *v;
            }
        }
        out[o] = '\0';
        return true;
    }
    return false;
}

static const char k_head[] =
    "<!DOCTYPE html><html><head><meta charset=utf-8>"
    "<meta name=viewport content='width=device-width,initial-scale=1'><title>Mochi setup</title>"
    "<style>body{font-family:sans-serif;background:#15171F;color:#F2F2F7;max-width:420px;margin:auto;padding:16px}"
    "h1{color:#7FD8BE}label{display:block;margin-top:14px}select,input{width:100%;padding:10px;font-size:16px;"
    "border-radius:8px;border:0;margin-top:4px;box-sizing:border-box}button{margin-top:20px;width:100%;padding:12px;"
    "font-size:18px;border:0;border-radius:10px;background:#7FD8BE;color:#15171F}small{color:#A0A4BC}</style>"
    "</head><body>";

/* ------------------------------------------------------------------ handlers */

static esp_err_t page_root(httpd_req_t *req)
{
    char *page = malloc(PAGE_MAX);
    if (page == NULL) {
        return httpd_resp_send_500(req);
    }
    size_t o = 0;
    page[0] = '\0';
    put(page, PAGE_MAX, &o, k_head);
    put(page, PAGE_MAX, &o, "<h1>Hi! I'm Mochi.</h1><p>Which Wi-Fi should I use?</p>"
                            "<form method=post action=/save><label>Network<select name=pick>");
    static char ssids[16][33];
    const int n = net_wifi_scan_results(ssids, 16);
    for (int i = 0; i < n; i++) {
        put(page, PAGE_MAX, &o, "<option value=\"");
        put_escaped(page, PAGE_MAX, &o, ssids[i]);
        put(page, PAGE_MAX, &o, "\">");
        put_escaped(page, PAGE_MAX, &o, ssids[i]);
        put(page, PAGE_MAX, &o, "</option>");
    }
    put(page, PAGE_MAX, &o, "<option value=\"\">Other (type it below)</option></select></label>"
                            "<label>Other network name <small>(only if not in the list)</small>"
                            "<input name=ssid maxlength=32></label>"
                            "<label>Password<input name=pass type=password maxlength=63></label>"
                            "<label>Time zone<select name=tz>");
    char opt[96];
    for (int i = 0; i < net_time_zone_count(); i++) {
        snprintf(opt, sizeof(opt), "<option value=%d%s>", i, i == net_time_zone_get() ? " selected" : "");
        put(page, PAGE_MAX, &o, opt);
        put_escaped(page, PAGE_MAX, &o, net_time_zone_label(i));
        put(page, PAGE_MAX, &o, "</option>");
    }
    put(page, PAGE_MAX, &o, "</select></label><button type=submit>Save</button></form>"
                            "<p><small>The password stays on Mochi and is only used to join this network.</small></p>"
                            "</body></html>");
    httpd_resp_set_type(req, "text/html");
    const esp_err_t err = httpd_resp_send(req, page, (ssize_t)o);
    free(page);
    return err;
}

static esp_err_t page_save(httpd_req_t *req)
{
    char body[FORM_MAX];
    if (req->content_len >= sizeof(body)) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Too long");
    }
    int got = 0;
    while (got < (int)req->content_len) {
        const int r = httpd_req_recv(req, body + got, req->content_len - got);
        if (r <= 0) {
            return ESP_FAIL;
        }
        got += r;
    }
    body[got] = '\0';

    char pick[33] = "", typed[33] = "", pass[64] = "", tz[8] = "";
    form_field(body, "pick", pick, sizeof(pick));
    form_field(body, "ssid", typed, sizeof(typed));
    const bool pass_ok = form_field(body, "pass", pass, sizeof(pass));
    if (form_field(body, "tz", tz, sizeof(tz))) {
        net_time_zone_set(atoi(tz));
    }
    const char *ssid = typed[0] != '\0' ? typed : pick;

    char page[1024];
    size_t o = 0;
    page[0] = '\0';
    put(page, sizeof(page), &o, k_head);
    if (!pass_ok || net_wifi_save(ssid, pass) != ESP_OK) {
        put(page, sizeof(page), &o, "<h1>Oops</h1><p>Please choose a network (and check the password length).</p>"
                                    "<p><a href=/ style=color:#7FD8BE>Back</a></p>");
    } else {
        put(page, sizeof(page), &o, "<h1>Thanks!</h1><p>Mochi is now joining <b>");
        put_escaped(page, sizeof(page), &o, ssid);
        put(page, sizeof(page), &o, "</b>.</p><p>This setup network closes in a moment. "
                                    "Mochi's screen shows when it's connected.</p>");
    }
    put(page, sizeof(page), &o, "</body></html>");
    memset(pass, 0, sizeof(pass));
    memset(body, 0, sizeof(body));
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, page, (ssize_t)o);
}

/* Phones probe special URLs to detect a captive portal: send everything else to the form. */
static esp_err_t redirect_404(httpd_req_t *req, httpd_err_code_t err)
{
    (void)err;
    httpd_resp_set_status(req, "302 Temporary Redirect");
    httpd_resp_set_hdr(req, "Location", "http://" NET_SETUP_AP_IP "/");
    return httpd_resp_send(req, "Redirect", HTTPD_RESP_USE_STRLEN);
}

/* ------------------------------------------------------------------ start/stop */

esp_err_t net_portal_start(esp_netif_t *ap_netif)
{
    /* DHCP option 114 tells phones "this network has a sign-in page" (captive portal URL) */
    static char uri[] = "http://" NET_SETUP_AP_IP;
    esp_netif_dhcps_stop(ap_netif);
    esp_netif_dhcps_option(ap_netif, ESP_NETIF_OP_SET, ESP_NETIF_CAPTIVEPORTAL_URI, uri, strlen(uri));
    esp_netif_dhcps_start(ap_netif);

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.max_open_sockets = 7;
    cfg.lru_purge_enable = true;
    esp_err_t err = httpd_start(&s_http, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "http server: %s", esp_err_to_name(err));
        return err;
    }
    const httpd_uri_t root = { .uri = "/", .method = HTTP_GET, .handler = page_root };
    const httpd_uri_t save = { .uri = "/save", .method = HTTP_POST, .handler = page_save };
    httpd_register_uri_handler(s_http, &root);
    httpd_register_uri_handler(s_http, &save);
    httpd_register_err_handler(s_http, HTTPD_404_NOT_FOUND, redirect_404);

    dns_server_config_t dns = DNS_SERVER_CONFIG_SINGLE("*", "WIFI_AP_DEF");
    s_dns = start_dns_server(&dns);
    ESP_LOGI(TAG, "setup page on http://" NET_SETUP_AP_IP " (network \"" NET_SETUP_AP_SSID "\")");
    return ESP_OK;
}

void net_portal_stop(void)
{
    if (s_dns != NULL) {
        stop_dns_server(s_dns);
        s_dns = NULL;
    }
    if (s_http != NULL) {
        httpd_stop(s_http);
        s_http = NULL;
    }
}
