#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include "ota_version.h"

/* Over-the-air updates from GitHub Releases (PLAN.md Phase 8b, README "Versions and releases").
 * check:   <repo>/releases/latest/download/version.json -> is there a newer version?
 * install: <repo>/releases/download/v<latest>/monster_pet.bin into the other app slot. The file
 *          must say it is that version, and ESP-IDF accepts it only if it is signed with the same
 *          key as the running firmware. The caller then restarts.
 * Both run in their own short-lived task and need a Wi-Fi connection (a net_wifi session) for
 * their whole run. <repo> is CONFIG_PET_OTA_REPO_URL. */

typedef enum {
    NET_OTA_IDLE,            /* not checked since start-up */
    NET_OTA_CHECKING,
    NET_OTA_UP_TO_DATE,
    NET_OTA_NONE_PUBLISHED,  /* the repository has no release (or one without version.json) */
    NET_OTA_AVAILABLE,       /* newer and installable over the air */
    NET_OTA_USB_ONLY,        /* newer, but its version.json says USB only */
    NET_OTA_CHECK_FAILED,
    NET_OTA_INSTALLING,
    NET_OTA_INSTALL_FAILED,
    NET_OTA_INSTALLED,       /* in the other slot, set to boot: restart to run it */
} net_ota_state_t;

/* Called from the OTA task on every state change; net_ota_busy() is already false for the end
 * states. Keep it short (post an event). */
typedef void (*net_ota_cb_t)(net_ota_state_t state);

typedef struct {
    net_ota_state_t state;
    bool installable;                 /* the last good check found a newer, installable version */
    char latest[OTA_VERSION_STR_MAX]; /* from the last good check ("" before) */
    char notes[OTA_NOTES_MAX];
    int progress;                     /* installing: 0..100, -1 until the download started */
    time_t checked;                   /* last good check, epoch; 0 = never or the clock wasn't set */
    int64_t checked_us;               /* last good check, uptime; 0 = never */
    char error[48];                   /* why the last check or install failed, for people */
} net_ota_status_t;

void net_ota_init(net_ota_cb_t cb);
bool net_ota_check(void);      /* false if a check or install is running */
bool net_ota_install(void);    /* false if busy or the last check found nothing installable */
bool net_ota_busy(void);
void net_ota_status(net_ota_status_t *out);
const char *net_ota_state_name(net_ota_state_t s);
