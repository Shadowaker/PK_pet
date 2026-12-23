/* ui_sim: run the firmware's LVGL UI on the desktop.
 *   ui_sim --screenshot out.png [--ms 1500]   render headless for <ms> of UI time, save a PNG
 *   ui_sim --screenshot f_%04d.png --ms 8000 --every 100
 *                                              save a frame every 100 ms (path is a printf pattern)
 *   --expr NAME    start in an expression (HAPPY, SAD, ...)
 *   --demo         change to the next expression every 1.5 s (UI time)
 *   --touch X,Y    a finger held at X,Y from 200 ms on (headless only)
 *   --toast TEXT   show a toast message (\n = new line)
 *   --egg P        egg hatching progress 0..1 (with --expr EGG)
 *   --menu / --stats   open the action menu / the stats panel (sample data)
 *   --page N       settings page 0..3 (with --settings) or menu page 0..1 (with --menu)
 *   --upd MODE     Updates page sample: uptodate (default), checking, install, usb, failed, never
 *   --notes TEXT   release notes for --upd install, laid out as on the board (pet_service.c)
 *   --update P[,ok|,fail]   the "Updating..." screen at P % (-1 = still connecting), or its result
 *   --care P,M     P poops (0..3) and need tags M (1 sick 2 hungry 4 tired 8 dirty 16 bored)
 *   --drag X0,Y0,X1,Y1,MS   a finger drag from 300 ms on (headless only)
 *   --batt P[,c]   battery icon at P percent (",c" = charging)
 *   --settings / --setup   the settings screen / its Wi-Fi setup page (sample data)
 *   --game MS      play the mini-game for MS ms of game time (scripted tilt) before the screenshot
 *   ui_sim                                     live SDL window (needs libsdl2-dev at build time)
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl.h"
#include "png_write.h"
#include "ui_demo.h"
#include "ui_face.h"
#include "ui_toast.h"
#include "ui_menu.h"
#include "ui_stats.h"
#include "ui_game.h"
#include "ui_settings.h"
#include "ui_status.h"
#include "ui_update.h"

#define SCREEN_W 240
#define SCREEN_H 240
#define STEP_MS  5

/* ------------------------------------------------------------------ headless */

static uint16_t s_fb[SCREEN_W * SCREEN_H];      /* RGB565, like the board */
static uint16_t s_draw_buf[SCREEN_W * SCREEN_H];
static uint32_t s_now_ms;                       /* simulated clock: deterministic screenshots */
static int s_start_expr = -1;
static int s_touch_x = -1, s_touch_y = -1;
static int s_drag[5] = { -1, 0, 0, 0, 0 };   /* x0, y0, x1, y1, ms */
static int s_page = -1;
static char s_toast[160];
static float s_egg = 0.0f;
static int s_poops;
static unsigned s_needs;
static bool s_menu, s_stats, s_settings, s_setup;
static int s_batt = -1;
static bool s_batt_chg;
static int s_game_ms = -1;
static const char *s_upd = "uptodate";
static const char *s_notes = "Fixes the stuck menu after a swipe";
static int s_update_pct = -2;             /* -2 = no updating screen */
static int s_update_result;               /* 0 none, 1 ok, -1 failed */
static snack_game_t s_game;

/* Mini-game driven by a scripted tilt: sways left and right. */
static void game_step(lv_timer_t *t)
{
    (void)t;
    const float tilt = 0.6f * lv_trigo_sin((int16_t)((s_now_ms / 8) % 360)) / 32767.0f;
    snack_game_update(&s_game, 33, tilt);
    ui_game_render(&s_game);
}

static void sim_menu_cb(ui_menu_item_t item)
{
    printf("ui_sim: menu item %d\n", (int)item);
}

static void fake_finger_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    if (s_drag[0] >= 0) {
        const int t = (int)s_now_ms - 300;
        const bool d = t >= 0 && t <= s_drag[4];
        const int k = t < 0 ? 0 : (t > s_drag[4] ? s_drag[4] : t);
        data->point.x = s_drag[0] + (s_drag[2] - s_drag[0]) * k / s_drag[4];
        data->point.y = s_drag[1] + (s_drag[3] - s_drag[1]) * k / s_drag[4];
        data->state = d ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
        return;
    }
    const bool down = s_touch_x >= 0 && s_now_ms >= 200;
    data->point.x = down ? s_touch_x : 0;
    data->point.y = down ? s_touch_y : 0;
    data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}
static bool s_demo;

#define DEMO_STEP_MS 1500

static void demo_next(lv_timer_t *t)
{
    (void)t;
    ui_face_set_expression((ui_expr_t)((ui_face_get_expression() + 1) % UI_EXPR_COUNT));
}

static void face_start(void)
{
    ui_face_create(lv_screen_active());
    if (s_start_expr >= 0) {
        ui_face_set_expression((ui_expr_t)s_start_expr);
    }
    if (s_demo) {
        lv_timer_create(demo_next, DEMO_STEP_MS, NULL);
    }
    ui_face_set_egg_progress(s_egg);
    ui_face_set_care(s_poops, s_needs);
    ui_menu_create(sim_menu_cb);
    ui_stats_create(NULL);
    if (s_menu) {
        ui_menu_open(false);
        if (s_page >= 0) {
            ui_menu_set_page(s_page);
        }
    }
    if (s_game_ms >= 0) {
        ui_game_create(NULL);
        snack_game_start(&s_game, 7);
        ui_game_show(true);
        ui_game_render(&s_game);
        lv_timer_create(game_step, 33, NULL);
    }
    ui_status_create();
    if (s_batt >= 0) {
        ui_status_battery(s_batt, s_batt_chg, 20);
    }
    if (s_settings || s_setup) {
        ui_settings_create(NULL);
        ui_settings_data_t d = {
            .wifi = "HomeNetwork - synced 04:12", .clock = "14:32", .date = "Thu 4 Dec",
            .zone = "Central Europe (Paris, Berlin, Rome, Madrid)", .volume = 60, .brightness = 80,
            .setup_mode = s_setup, .setup_ssid = "Mochi-Setup", .setup_ip = "192.168.4.1",
            .version = "0.9.0", .built = "Dec 21 2026", .update = "Up to date\nchecked today 04:12",
            .update_button = UI_UPD_CHECK,
        };
        if (strcmp(s_upd, "checking") == 0) {
            d.update = "Asking GitHub...";
            d.update_button = UI_UPD_BUSY;
            d.update_button_text = "Checking...";
        } else if (strcmp(s_upd, "install") == 0) {
            static char status[120];   /* the same text as pet_service.c builds for NET_OTA_AVAILABLE */
            snprintf(status, sizeof(status), "%s is ready!%s%s", "0.9.1", s_notes[0] != '\0' ? "\n" : "", s_notes);
            d.update = status;
            d.update_button = UI_UPD_INSTALL;
            d.update_button_text = "Install 0.9.1";
        } else if (strcmp(s_upd, "usb") == 0) {
            d.update = "0.10.0 is out, but it needs\na USB cable to install";
        } else if (strcmp(s_upd, "failed") == 0) {
            d.update = "Couldn't check: can't reach\nthe Wi-Fi network";
        } else if (strcmp(s_upd, "never") == 0) {
            d.update = "Not checked yet";
        }
        ui_settings_show(&d);
        if (s_page >= 0) {
            ui_settings_set_page(s_page);
        }
    }
    if (s_stats) {
        const ui_stats_data_t d = { "Mochi", "BABY", "HUNGRY", 135, 21, 64, 55, 38, 92, 1, false, 76, true };
        ui_stats_show(&d);
    }
    if (s_update_pct > -2) {
        ui_update_create();
        ui_update_show("0.9.0", "0.9.1");
        if (s_update_result != 0) {
            ui_update_result(s_update_result > 0, s_update_result > 0 ? "Done! Restarting..."
                                                                     : "The download stopped.\nMochi keeps 0.9.0.");
        } else if (s_update_pct >= 0) {
            ui_update_progress(s_update_pct, "Downloading...");
        }
    }
    if (s_toast[0] != '\0') {
        ui_toast_show(s_toast, 60000);
    }
}

static uint32_t sim_tick(void)
{
    return s_now_ms;
}

static void flush_to_fb(lv_display_t *disp, const lv_area_t *area, uint8_t *px)
{
    const uint16_t *src = (const uint16_t *)px;
    for (int32_t y = area->y1; y <= area->y2; y++) {
        for (int32_t x = area->x1; x <= area->x2; x++) {
            s_fb[y * SCREEN_W + x] = *src++;
        }
    }
    lv_display_flush_ready(disp);
}

static int save_png(const char *path)
{
    static uint8_t rgb[SCREEN_W * SCREEN_H * 3];
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        const uint16_t c = s_fb[i];
        const uint8_t r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
        rgb[i * 3 + 0] = (uint8_t)((r << 3) | (r >> 2));
        rgb[i * 3 + 1] = (uint8_t)((g << 2) | (g >> 4));
        rgb[i * 3 + 2] = (uint8_t)((b << 3) | (b >> 2));
    }
    return png_write_rgb(path, rgb, SCREEN_W, SCREEN_H);
}

static int run_screenshot(const char *path, uint32_t ms, uint32_t every)
{
    lv_tick_set_cb(sim_tick);
    lv_display_t *disp = lv_display_create(SCREEN_W, SCREEN_H);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(disp, s_draw_buf, NULL, sizeof(s_draw_buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flush_to_fb);
    lv_indev_t *finger = lv_indev_create();
    lv_indev_set_type(finger, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(finger, fake_finger_read);

    face_start();

    int frame = 0;
    while (s_now_ms < ms) {
        s_now_ms += STEP_MS;
        lv_timer_handler();
        if (every > 0 && s_now_ms % every == 0) {
            char name[512];
            snprintf(name, sizeof(name), path, frame++);
            lv_refr_now(disp);
            if (save_png(name) != 0) {
                fprintf(stderr, "ui_sim: cannot write %s\n", name);
                return 1;
            }
        }
    }
    if (every > 0) {
        printf("ui_sim: wrote %d frames (%u ms of UI time, one every %u ms)\n", frame, (unsigned)ms, (unsigned)every);
        return 0;
    }
    lv_refr_now(disp);
    if (save_png(path) != 0) {
        fprintf(stderr, "ui_sim: cannot write %s\n", path);
        return 1;
    }
    printf("ui_sim: wrote %s (%u ms of UI time)\n", path, (unsigned)ms);
    return 0;
}

/* ------------------------------------------------------------------ live window */

#if UI_SIM_HAVE_SDL
#include <unistd.h>
static int run_window(void)
{
    lv_display_t *disp = lv_sdl_window_create(SCREEN_W, SCREEN_H);
    lv_sdl_window_set_zoom(disp, 2);
    lv_sdl_mouse_create(); /* mouse = finger */
    face_start();
    ui_demo_start(); /* click to cycle expressions */
    for (;;) {
        uint32_t wait = lv_timer_handler();
        usleep((wait > 0 ? wait : 1) * 1000);
    }
    return 0;
}
#endif

int main(int argc, char **argv)
{
    const char *shot = NULL;
    uint32_t ms = 1000;
    uint32_t every = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) {
            shot = argv[++i];
        } else if (strcmp(argv[i], "--ms") == 0 && i + 1 < argc) {
            ms = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--every") == 0 && i + 1 < argc) {
            every = (uint32_t)strtoul(argv[++i], NULL, 10);
            if (every % STEP_MS != 0) {
                fprintf(stderr, "ui_sim: --every must be a multiple of %d\n", STEP_MS);
                return 2;
            }
        } else if (strcmp(argv[i], "--expr") == 0 && i + 1 < argc) {
            const char *name = argv[++i];
            for (int e = 0; e < UI_EXPR_COUNT; e++) {
                if (strcmp(name, ui_face_expr_name((ui_expr_t)e)) == 0) {
                    s_start_expr = e;
                }
            }
            if (s_start_expr < 0) {
                fprintf(stderr, "ui_sim: unknown expression %s\n", name);
                return 2;
            }
        } else if (strcmp(argv[i], "--touch") == 0 && i + 1 < argc) {
            if (sscanf(argv[++i], "%d,%d", &s_touch_x, &s_touch_y) != 2) {
                fprintf(stderr, "ui_sim: --touch wants X,Y\n");
                return 2;
            }
        } else if (strcmp(argv[i], "--toast") == 0 && i + 1 < argc) {
            const char *in = argv[++i];
            size_t o = 0;
            for (; *in != '\0' && o + 1 < sizeof(s_toast); in++) {
                if (in[0] == '\\' && in[1] == 'n') {
                    s_toast[o++] = '\n';
                    in++;
                } else {
                    s_toast[o++] = *in;
                }
            }
            s_toast[o] = '\0';
        } else if (strcmp(argv[i], "--care") == 0 && i + 1 < argc) {
            if (sscanf(argv[++i], "%d,%u", &s_poops, &s_needs) != 2) {
                fprintf(stderr, "ui_sim: --care wants POOPS,NEEDMASK (1 sick 2 hungry 4 tired 8 dirty 16 bored)\n");
                return 2;
            }
        } else if (strcmp(argv[i], "--egg") == 0 && i + 1 < argc) {
            s_egg = strtof(argv[++i], NULL);
        } else if (strcmp(argv[i], "--game") == 0 && i + 1 < argc) {
            s_game_ms = atoi(argv[++i]);
            ms = (uint32_t)s_game_ms;
        } else if (strcmp(argv[i], "--batt") == 0 && i + 1 < argc) {
            s_batt = atoi(argv[++i]);
            s_batt_chg = strstr(argv[i], ",c") != NULL;
        } else if (strcmp(argv[i], "--page") == 0 && i + 1 < argc) {
            s_page = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--drag") == 0 && i + 1 < argc) {
            if (sscanf(argv[++i], "%d,%d,%d,%d,%d", &s_drag[0], &s_drag[1], &s_drag[2], &s_drag[3], &s_drag[4]) != 5 ||
                s_drag[4] <= 0) {
                fprintf(stderr, "ui_sim: --drag wants X0,Y0,X1,Y1,MS\n");
                return 2;
            }
        } else if (strcmp(argv[i], "--upd") == 0 && i + 1 < argc) {
            s_upd = argv[++i];
        } else if (strcmp(argv[i], "--notes") == 0 && i + 1 < argc) {
            s_notes = argv[++i];
        } else if (strcmp(argv[i], "--update") == 0 && i + 1 < argc) {
            s_update_pct = atoi(argv[++i]);
            s_update_result = strstr(argv[i], ",ok") != NULL ? 1 : strstr(argv[i], ",fail") != NULL ? -1 : 0;
        } else if (strcmp(argv[i], "--settings") == 0) {
            s_settings = true;
        } else if (strcmp(argv[i], "--setup") == 0) {
            s_setup = true;
        } else if (strcmp(argv[i], "--menu") == 0) {
            s_menu = true;
        } else if (strcmp(argv[i], "--stats") == 0) {
            s_stats = true;
        } else if (strcmp(argv[i], "--demo") == 0) {
            s_demo = true;
        } else {
            fprintf(stderr, "usage: %s [--screenshot out.png] [--ms N] [--every N] [--expr NAME] [--demo] [--touch X,Y] [--toast TEXT] [--egg P] [--menu] [--stats] [--game MS] [--settings] [--setup] [--batt P[,c]] [--page N] [--upd MODE] [--notes TEXT] [--update P[,ok|,fail]] [--drag X0,Y0,X1,Y1,MS] [--care POOPS,MASK]\n", argv[0]);
            return 2;
        }
    }

    lv_init();
    if (shot != NULL) {
        return run_screenshot(shot, ms, every);
    }
#if UI_SIM_HAVE_SDL
    return run_window();
#else
    fprintf(stderr, "ui_sim: built without SDL2; use --screenshot (sudo apt install libsdl2-dev for a window)\n");
    return 2;
#endif
}
