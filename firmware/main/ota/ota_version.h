#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Versions and the release manifest (version.json) for over-the-air updates (PLAN.md Phase 8b,
 * README "Versions and releases"). Pure C, no ESP-IDF: host-tested in tests/pet_host.
 *
 * version.json, attached to every GitHub release next to monster_pet.bin:
 *   { "version": "0.9.1", "usb_only": false, "notes": "Fixes the stuck menu" }
 * "version" is required; "usb_only" (default false) and "notes" are optional; other keys are
 * ignored, so later releases can add some. */

typedef struct {
    uint16_t major, minor, patch;
} ota_version_t;

/* "MAJOR.MINOR.PATCH", an optional leading 'v' (a tag name), nothing else. */
bool ota_version_parse(const char *s, ota_version_t *out);
int ota_version_cmp(const ota_version_t *a, const ota_version_t *b);   /* <0, 0, >0 */

#define OTA_VERSION_STR_MAX 18   /* "65535.65535.65535" + NUL */
#define OTA_NOTES_MAX       80

typedef struct {
    ota_version_t version;
    char version_str[OTA_VERSION_STR_MAX];   /* as written, without a leading 'v' */
    bool usb_only;                           /* new partition table or bootloader: USB flash only */
    char notes[OTA_NOTES_MAX];               /* "" if none; cut to fit */
} ota_manifest_t;

typedef enum {
    OTA_MANIFEST_OK,
    OTA_MANIFEST_NOT_JSON,      /* not a JSON object */
    OTA_MANIFEST_NO_VERSION,    /* "version" missing or not a string */
    OTA_MANIFEST_BAD_VERSION,   /* "version" isn't MAJOR.MINOR.PATCH */
} ota_manifest_result_t;

ota_manifest_result_t ota_manifest_parse(const char *json, size_t len, ota_manifest_t *out);

/* What to do with a release, given the running version (only strictly newer counts). */
typedef enum {
    OTA_OFFER_NONE,       /* same or older, or the running version can't be read */
    OTA_OFFER_INSTALL,    /* newer: can be installed over the air */
    OTA_OFFER_USB_ONLY,   /* newer, but only over USB: just say it exists */
} ota_offer_t;

ota_offer_t ota_offer(const char *running_version, const ota_manifest_t *m);
