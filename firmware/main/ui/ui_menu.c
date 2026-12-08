#include "ui_menu.h"

#define PANEL_H     230
#define ROW_H       26
#define SLIDE_MS    180
#define PANEL_BG    0x23263A
#define TEXT        0xF2F2F7

static lv_obj_t *s_panel;
static lv_obj_t *s_sleep_label;
static ui_menu_cb_t s_cb;
static bool s_open;

static const struct {
    const char *text;
    uint32_t dot;
} k_items[] = {
    [UI_MENU_FEED]  = { "Feed",  0xFFA94D },
    [UI_MENU_PLAY]  = { "Play",  0xFF6B9A },
    [UI_MENU_GAME]  = { "Game",  0xFFD166 },
    [UI_MENU_CLEAN] = { "Clean", 0x5CC8FF },
    [UI_MENU_MEDICINE] = { "Medicine", 0xFF6B6B },
    [UI_MENU_SLEEP] = { "Sleep", 0xA78BFA },
    [UI_MENU_STATS] = { "Stats", 0x7FD8BE },
    [UI_MENU_SETTINGS] = { "Settings", 0xA0A4BC },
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

static void on_row(lv_event_t *e)
{
    const ui_menu_item_t item = (ui_menu_item_t)(uintptr_t)lv_event_get_user_data(e);
    ui_menu_close();
    if (s_cb != NULL) {
        s_cb(item);
    }
}

static void on_gesture(lv_event_t *e)
{
    (void)e;
    if (lv_indev_get_gesture_dir(lv_indev_active()) == LV_DIR_BOTTOM) {
        ui_menu_close();
        if (s_cb != NULL) {
            s_cb(UI_MENU_CLOSED);
        }
    }
}

void ui_menu_create(ui_menu_cb_t cb)
{
    s_cb = cb;
    const int32_t sw = lv_display_get_horizontal_resolution(NULL);
    const int32_t sh = lv_display_get_vertical_resolution(NULL);

    /* The top layer must never scroll: a panel parked below the screen would make it scrollable,
     * and a vertical drag would then scroll it instead of producing the swipe-down gesture. */
    lv_obj_set_scrollable(lv_layer_top(), false);
    s_panel = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_panel);
    lv_obj_set_size(s_panel, sw, PANEL_H + 20);   /* +20 hidden below the screen: rounded top only */
    lv_obj_set_pos(s_panel, 0, sh);
    lv_obj_set_style_bg_color(s_panel, lv_color_hex(PANEL_BG), 0);
    lv_obj_set_style_bg_opa(s_panel, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_panel, 18, 0);
    lv_obj_set_style_pad_top(s_panel, 10, 0);
    lv_obj_set_scrollable(s_panel, false);
    lv_obj_add_event_cb(s_panel, on_gesture, LV_EVENT_GESTURE, NULL);
    lv_obj_set_gesture_bubble(s_panel, false);   /* gestures stop at the panel (else they're lost) */
    lv_obj_set_hidden(s_panel, true);

    /* little grab handle */
    lv_obj_t *handle = lv_obj_create(s_panel);
    lv_obj_remove_style_all(handle);
    lv_obj_set_size(handle, 36, 4);
    lv_obj_set_style_bg_color(handle, lv_color_hex(0x5A5E78), 0);
    lv_obj_set_style_bg_opa(handle, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(handle, 2, 0);
    lv_obj_align(handle, LV_ALIGN_TOP_MID, 0, -4);

    for (int i = 0; i < UI_MENU_CLOSED; i++) {
        lv_obj_t *row = lv_obj_create(s_panel);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, sw - 24, ROW_H - 4);
        lv_obj_set_pos(row, 12, 4 + i * ROW_H);
        lv_obj_set_style_radius(row, 10, 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(0x34384F), 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(0x4A4F6B), LV_STATE_PRESSED);
        lv_obj_set_scrollable(row, false);
        lv_obj_add_event_cb(row, on_row, LV_EVENT_CLICKED, (void *)(uintptr_t)i);

        lv_obj_t *dot = lv_obj_create(row);
        lv_obj_remove_style_all(dot);
        lv_obj_set_size(dot, 14, 14);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(k_items[i].dot), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_align(dot, LV_ALIGN_LEFT_MID, 14, 0);
        lv_obj_set_clickable(dot, false);

        lv_obj_t *label = lv_label_create(row);
        lv_label_set_text(label, k_items[i].text);
        lv_obj_set_style_text_font(label, &lv_font_montserrat_20, 0);
        lv_obj_set_style_text_color(label, lv_color_hex(TEXT), 0);
        lv_obj_align(label, LV_ALIGN_LEFT_MID, 40, 0);
        if (i == UI_MENU_SLEEP) {
            s_sleep_label = label;
        }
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
    const int32_t sh = lv_display_get_vertical_resolution(NULL);
    lv_obj_set_hidden(s_panel, false);
    lv_obj_move_foreground(s_panel);
    slide(sh, sh - PANEL_H, NULL);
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
