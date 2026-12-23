#include "ota_version.h"
#include "cJSON.h"

#include <string.h>

/* One number: 1-5 digits, at most 65535; no leading zeros except "0" itself (semver). */
static const char *number(const char *p, uint16_t *out)
{
    if (*p < '0' || *p > '9' || (p[0] == '0' && p[1] >= '0' && p[1] <= '9')) {
        return NULL;
    }
    uint32_t v = 0;
    int digits = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (uint32_t)(*p++ - '0');
        if (++digits > 5 || v > 65535) {
            return NULL;
        }
    }
    *out = (uint16_t)v;
    return p;
}

bool ota_version_parse(const char *s, ota_version_t *out)
{
    if (s == NULL) {
        return false;
    }
    if (*s == 'v') {
        s++;
    }
    ota_version_t v;
    const char *p = number(s, &v.major);
    if (p == NULL || *p++ != '.' || (p = number(p, &v.minor)) == NULL || *p++ != '.' ||
        (p = number(p, &v.patch)) == NULL || *p != '\0') {
        return false;
    }
    *out = v;
    return true;
}

int ota_version_cmp(const ota_version_t *a, const ota_version_t *b)
{
    if (a->major != b->major) {
        return a->major < b->major ? -1 : 1;
    }
    if (a->minor != b->minor) {
        return a->minor < b->minor ? -1 : 1;
    }
    if (a->patch != b->patch) {
        return a->patch < b->patch ? -1 : 1;
    }
    return 0;
}

/* Copies at most dst_len - 1 bytes, never cutting a UTF-8 character in half. */
static void copy_utf8(char *dst, size_t dst_len, const char *src)
{
    size_t n = strlen(src);
    if (n >= dst_len) {
        n = dst_len - 1;
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) {
            n--;   /* src[n] continues a character: cut before that character starts */
        }
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

ota_manifest_result_t ota_manifest_parse(const char *json, size_t len, ota_manifest_t *out)
{
    memset(out, 0, sizeof(*out));
    cJSON *root = cJSON_ParseWithLength(json, len);
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return OTA_MANIFEST_NOT_JSON;
    }
    ota_manifest_result_t r = OTA_MANIFEST_OK;
    const cJSON *ver = cJSON_GetObjectItemCaseSensitive(root, "version");
    if (!cJSON_IsString(ver)) {
        r = OTA_MANIFEST_NO_VERSION;
    } else if (!ota_version_parse(ver->valuestring, &out->version)) {
        r = OTA_MANIFEST_BAD_VERSION;
    } else {
        const char *v = ver->valuestring[0] == 'v' ? ver->valuestring + 1 : ver->valuestring;
        copy_utf8(out->version_str, sizeof(out->version_str), v);   /* fits: parse checked it */
        out->usb_only = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "usb_only"));
        const cJSON *notes = cJSON_GetObjectItemCaseSensitive(root, "notes");
        if (cJSON_IsString(notes)) {
            copy_utf8(out->notes, sizeof(out->notes), notes->valuestring);
        }
    }
    cJSON_Delete(root);
    return r;
}

ota_offer_t ota_offer(const char *running_version, const ota_manifest_t *m)
{
    ota_version_t running;
    if (!ota_version_parse(running_version, &running) || ota_version_cmp(&m->version, &running) <= 0) {
        return OTA_OFFER_NONE;
    }
    return m->usb_only ? OTA_OFFER_USB_ONLY : OTA_OFFER_INSTALL;
}
