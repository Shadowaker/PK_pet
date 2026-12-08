#include "ui_menu.h"

/* Full-screen action menu: two pages of 2 x 2 tiles, swipe left/right between them (owner,
 * 2026-12-08). Page 1 = everyday care, page 2 = the rest. Always opens on page 1. */

#define PAGES       2
#define PER_PAGE    4
#define SLIDE_MS    180
#define PANEL_BG    0x23263A
#define TILE_TEXT   0x15171F
#define DOT_ON      0x7FD8BE
#define DOT_OFF     0x4A4F6B
#define MARGIN      12
#define GAP         8
#define TILE_TOP    14
#define TILE_H      86

static lv_obj_t *s_panel, *s_tiles, *s_page[PAGES], *s_dot[PAGES];
static lv_obj_t *s_sleep_label;
static ui_menu_cb_t s_cb;
static bool s_open;

static const struct {
    const char *text;
    uint32_t color;
} k_items[] = {
    [UI_MENU_FEED]     = { "Feed",     0xFFA94D },
    [UI_MENU_PLAY]     = { "Play",     0xFF6B9A },
    [UI_MENU_GAME]     = { "Game",     0xFFD166 },
    [UI_MENU_CLEAN]    = { "Clean",    0x5CC8FF },
    [UI_MENU_MEDICINE] = { "Medicine", 0xFF6B6B },
    [UI_MENU_SLEEP]    = { "Sleep",    0xA78BFA },
    [UI_MENU_STATS]    = { "Stats",    0x7FD8BE },
    [UI_MENU_SETTINGS] = { "Settings", 0xA0A4BC },
};

/* Order by how often each is used (owner): left to right, top to bottom. */
static const ui_menu_item_t k_layout[PAGES][PER_PAGE] = {
    { UI_MENU_FEED, UI_MENU_PLAY, UI_MENU_CLEAN, UI_MENU_SLEEP },
    { UI_MENU_GAME, UI_MENU_MEDICINE, UI_MENU_STATS, UI_MENU_SETTINGS },
};

static void set_y(void *obj, int32_t y)
{
    lv_obj_set_y((lv_obj_t *)obj, y);
}

static void slide(int32_t from, int32_t to, lv_anim_completed_cb_t done)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_panel);
    lv_anim_set_exec_cb(&a, set_y);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, SLIDE_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    if (done != NULL) {
        lv_anim_set_completed_cb(&a, done);
    }
    lv_anim_start(&a);
}

static void hidden_done(lv_anim_t *a)
{
    (void)a;
    lv_obj_set_hidden(s_panel, true);
}

static void update_dots(void)
{
    lv_obj_t *act = lv_tileview_get_tile_active(s_tiles);
    for (int i = 0; i < PAGES; i++) {
        const bool on = s_page[i] == act;
        lv_obj_set_style_bg_color(s_dot[i], lv_color_hex(on ? DOT_ON : DOT_OFF), 0);
        lv_obj_set_width(s_dot[i], on ? 18 : 8);
    }
}

static void on_page(lv_event_t *e)
{
    (void)e;
    update_dots();
}

static void on_tile(lv_event_t *e)
{
    const ui_menu_item_t item = (ui_menu_item_t)(uintptr_t)lv_event_get_user_data(e);
    ui_menu_close();
    if (s_cb != NULL) {
        s_cb(item);
    }
}

/* Swipe down anywhere on the menu closes it (left/right is the tileview's). */
static void on_gesture(lv_event_t *e)
{
    (void)e;
    lv_indev_t *indev = lv_indev_active();
    if (indev != NULL && lv_indev_get_gesture_dir(indev) == LV_DIR_BOTTOM) {
        lv_indev_wait_release(indev);
        ui_menu_close();
        if (s_cb != NULL) {
            s_cb(UI_MENU_CLOSED);
        }
    }
}

static void tile_create(lv_obj_t *page, int slot, ui_menu_item_t item)
{
    const int32_t w = (lv_display_get_horizontal_resolution(NULL) - 2 * MARGIN - GAP) / 2;
    lv_obj_t *t = lv_obj_create(page);
    lv_obj_remove_style_all(t);
    lv_obj_set_size(t, w, TILE_H);
    lv_obj_set_pos(t, MARGIN + (slot % 2) * (w + GAP), TILE_TOP + (slot / 2) * (TILE_H + GAP));
    lv_obj_set_style_radius(t, 16, 0);
    lv_obj_set_style_bg_color(t, lv_color_hex(k_items[item].color), 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_70, LV_STATE_PRESSED);
    lv_obj_set_scrollable(t, false);
    lv_obj_add_event_cb(t, on_tile, LV_EVENT_CLICKED, (void *)(uintptr_t)item);

    lv_obj_t *label = lv_label_create(t);
    lv_label_set_text(label, k_items[item].text);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(TILE_TEXT), 0);
    lv_obj_center(label);
    if (item == UI_MENU_SLEEP) {
        s_sleep_label = label;
    }
}

void ui_menu_create(ui_menu_cb_t cb)
{
    s_cb = cb;
    const int32_t sh = lv_display_get_vertical_resolution(NULL);

    /* The top layer must never scroll: a panel parked below the screen would make it scrollable,
     * and a vertical drag would then scroll it instead of producing the swipe-down gesture. */
    lv_obj_set_scrollable(lv_layer_top(), false);
    s_panel = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_panel);
    lv_obj_set_size(s_panel, lv_pct(100), lv_pct(100));
    lv_obj_set_pos(s_panel, 0, sh);
    lv_obj_set_style_bg_color(s_panel, lv_color_hex(PANEL_BG), 0);
    lv_obj_set_style_bg_opa(s_panel, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(s_panel, false);
    lv_obj_add_event_cb(s_panel, on_gesture, LV_EVENT_GESTURE, NULL);
    lv_obj_set_gesture_bubble(s_panel, false);   /* gestures stop at the panel (else they're lost) */
    lv_obj_set_hidden(s_panel, true);

    /* Pages side by side, swipe left/right (as in ui_settings.c) */
    s_tiles = lv_tileview_create(s_panel);
    lv_obj_set_size(s_tiles, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(s_tiles, LV_OPA_TRANSP, 0);
    lv_obj_set_scrollbar_mode(s_tiles, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_event_cb(s_tiles, on_page, LV_EVENT_VALUE_CHANGED, NULL);
    for (int p = 0; p < PAGES; p++) {
        s_page[p] = lv_tileview_add_tile(s_tiles, (uint8_t)p, 0, p == 0 ? LV_DIR_RIGHT : LV_DIR_LEFT);
        for (int i = 0; i < PER_PAGE; i++) {
            tile_create(s_page[p], i, k_layout[p][i]);
        }
    }

    /* Page dots */
    lv_obj_t *dots = lv_obj_create(s_panel);
    lv_obj_remove_style_all(dots);
    lv_obj_set_size(dots, 80, 10);
    lv_obj_align(dots, LV_ALIGN_BOTTOM_MID, 0, -12);
    lv_obj_set_flex_flow(dots, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(dots, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(dots, 6, 0);
    lv_obj_set_clickable(dots, false);
    for (int i = 0; i < PAGES; i++) {
        s_dot[i] = lv_obj_create(dots);
        lv_obj_remove_style_all(s_dot[i]);
        lv_obj_set_size(s_dot[i], 8, 8);
        lv_obj_set_style_radius(s_dot[i], 4, 0);
        lv_obj_set_style_bg_opa(s_dot[i], LV_OPA_COVER, 0);
        lv_obj_set_clickable(s_dot[i], false);
    }
    update_dots();
}

void ui_menu_set_page(int page)
{
    if (s_tiles != NULL && page >= 0 && page < PAGES) {
        /* by index: lv_tileview_set_tile() reads stale positions (ui_settings.c lesson) */
        lv_tileview_set_tile_by_index(s_tiles, (uint32_t)page, 0, LV_ANIM_OFF);
        update_dots();
    }
}

void ui_menu_open(bool pet_asleep)
{
    if (s_panel == NULL) {
        return;
    }
    lv_label_set_text(s_sleep_label, pet_asleep ? "Wake" : "Sleep");
    if (s_open) {
        return;
    }
    s_open = true;
    ui_menu_set_page(0);   /* always the everyday page first (owner) */
    const int32_t sh = lv_display_get_vertical_resolution(NULL);
    lv_obj_set_hidden(s_panel, false);
    lv_obj_move_foreground(s_panel);
    slide(sh, 0, NULL);
}

void ui_menu_close(void)
{
    if (s_panel == NULL || !s_open) {
        return;
    }
    s_open = false;
    const int32_t sh = lv_display_get_vertical_resolution(NULL);
    slide(lv_obj_get_y(s_panel), sh, hidden_done);
}

bool ui_menu_is_open(void)
{
    return s_open;
}
