#include "ui_settings.h"
#include "lvgl.h"

#include <string.h>

#define BG       0x23263A
#define TEXT     0xF2F2F7
#define DIM      0xA0A4BC
#define ACCENT   0x7FD8BE
#define DANGER   0xFF6B6B
#define BTN      0x34384F
#define DARK     0x15171F

#define PAGES    3

static ui_settings_cb_t s_cb;
static lv_obj_t *s_panel, *s_tiles, *s_tile[PAGES], *s_dot[PAGES], *s_setup, *s_confirm;
static lv_obj_t *s_wifi, *s_clock, *s_date, *s_zone, *s_vol, *s_vol_val, *s_bright, *s_bright_val, *s_setup_text;
static bool s_dragging;   /* don't overwrite a slider while the finger is on it */

/* ------------------------------------------------------------------ building blocks */

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, text);
    return l;
}

static lv_obj_t *button(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t bg, uint32_t fg, int w,
                        int h)
{
    lv_obj_t *b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_60, LV_STATE_PRESSED);
    lv_obj_set_scrollable(b, false);
    lv_obj_t *l = label(b, font, fg, text);
    lv_obj_center(l);
    return b;
}

static lv_obj_t *title(lv_obj_t *parent, const char *text)
{
    lv_obj_t *t = label(parent, &lv_font_montserrat_20, ACCENT, text);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 8);
    return t;
}

static void emit(ui_settings_action_t a, int v)
{
    if (s_cb != NULL) {
        s_cb(a, v);
    }
}

/* ------------------------------------------------------------------ events */

static void on_wifi(lv_event_t *e)        { (void)e; emit(UI_SET_WIFI_SETUP, 0); }
static void on_sync(lv_event_t *e)        { (void)e; emit(UI_SET_WIFI_SYNC, 0); }
static void on_wifi_cancel(lv_event_t *e) { (void)e; emit(UI_SET_WIFI_CANCEL, 0); }
static void on_tz_prev(lv_event_t *e)     { (void)e; emit(UI_SET_TZ_PREV, 0); }
static void on_tz_next(lv_event_t *e)     { (void)e; emit(UI_SET_TZ_NEXT, 0); }
static void on_reset(lv_event_t *e)       { (void)e; lv_obj_set_hidden(s_confirm, false); }
static void on_reset_no(lv_event_t *e)    { (void)e; lv_obj_set_hidden(s_confirm, true); }
static void on_reset_yes(lv_event_t *e)
{
    (void)e;
    lv_obj_set_hidden(s_confirm, true);
    ui_settings_hide();
    emit(UI_SET_RESET_PET, 0);
}

static void on_slider(lv_event_t *e)
{
    lv_obj_t *sl = lv_event_get_target(e);
    const lv_event_code_t code = lv_event_get_code(e);
    const int v = (int)lv_slider_get_value(sl);
    lv_label_set_text_fmt(sl == s_vol ? s_vol_val : s_bright_val, "%d%%", v);
    s_dragging = code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING || code == LV_EVENT_VALUE_CHANGED;
    if (code == LV_EVENT_RELEASED) {
        s_dragging = false;
        emit(sl == s_vol ? UI_SET_VOLUME : UI_SET_BRIGHTNESS, v);
    }
}

/* Swipe down anywhere on the settings closes them. */
static void on_gesture(lv_event_t *e)
{
    (void)e;
    lv_indev_t *indev = lv_indev_active();
    if (indev != NULL && lv_indev_get_gesture_dir(indev) == LV_DIR_BOTTOM && lv_obj_is_hidden(s_confirm)) {
        lv_indev_wait_release(indev);
        ui_settings_hide();
        emit(UI_SET_CLOSE, 0);
    }
}

static void update_dots(void)
{
    lv_obj_t *act = lv_tileview_get_tile_active(s_tiles);
    for (int i = 0; i < PAGES; i++) {
        const bool on = s_tile[i] == act;
        lv_obj_set_style_bg_color(s_dot[i], lv_color_hex(on ? ACCENT : 0x4A4F6B), 0);
        lv_obj_set_width(s_dot[i], on ? 18 : 8);
    }
}

static void on_page(lv_event_t *e)
{
    (void)e;
    update_dots();
}

static lv_obj_t *slider(lv_obj_t *parent, int y, int min, int max, lv_obj_t **value_label)
{
    lv_obj_t *s = lv_slider_create(parent);
    lv_obj_set_size(s, 150, 16);
    lv_obj_set_pos(s, 20, y);
    lv_slider_set_range(s, min, max);
    lv_obj_set_style_bg_color(s, lv_color_hex(BTN), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s, lv_color_hex(ACCENT), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, lv_color_hex(TEXT), LV_PART_KNOB);
    lv_obj_set_style_pad_all(s, 8, LV_PART_KNOB);              /* big knob: easy to grab */
    lv_obj_set_ext_click_area(s, 14);
    lv_obj_set_scroll_chain_hor(s, false);   /* dragging the slider moves it, not the page */
    lv_obj_add_event_cb(s, on_slider, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s, on_slider, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(s, on_slider, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s, on_slider, LV_EVENT_RELEASED, NULL);
    *value_label = label(parent, &lv_font_montserrat_20, TEXT, "");
    lv_obj_set_pos(*value_label, 180, y - 4);
    return s;
}

/* ------------------------------------------------------------------ pages */

static void page_wifi_time(lv_obj_t *t)
{
    title(t, "Wi-Fi & Time");
    s_wifi = label(t, &lv_font_montserrat_14, TEXT, "");
    lv_obj_set_size(s_wifi, 216, 18);
    lv_label_set_long_mode(s_wifi, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_wifi, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_wifi, LV_ALIGN_TOP_MID, 0, 38);
    lv_obj_t *w = button(t, "Set up Wi-Fi", &lv_font_montserrat_14, BTN, ACCENT, 104, 40);
    lv_obj_align(w, LV_ALIGN_TOP_MID, -56, 60);
    lv_obj_add_event_cb(w, on_wifi, LV_EVENT_CLICKED, NULL);
    lv_obj_t *sy = button(t, LV_SYMBOL_REFRESH " Sync now", &lv_font_montserrat_14, BTN, ACCENT, 104, 40);
    lv_obj_align(sy, LV_ALIGN_TOP_MID, 56, 60);
    lv_obj_add_event_cb(sy, on_sync, LV_EVENT_CLICKED, NULL);

    s_clock = label(t, &lv_font_montserrat_28, TEXT, "");
    lv_obj_align(s_clock, LV_ALIGN_TOP_MID, 0, 108);
    s_date = label(t, &lv_font_montserrat_14, DIM, "");
    lv_obj_align(s_date, LV_ALIGN_TOP_MID, 0, 142);

    lv_obj_t *prev = button(t, LV_SYMBOL_LEFT, &lv_font_montserrat_20, BTN, TEXT, 40, 40);
    lv_obj_set_pos(prev, 12, 166);
    lv_obj_add_event_cb(prev, on_tz_prev, LV_EVENT_CLICKED, NULL);
    lv_obj_t *next = button(t, LV_SYMBOL_RIGHT, &lv_font_montserrat_20, BTN, TEXT, 40, 40);
    lv_obj_set_pos(next, 188, 166);
    lv_obj_add_event_cb(next, on_tz_next, LV_EVENT_CLICKED, NULL);
    s_zone = label(t, &lv_font_montserrat_14, TEXT, "");
    lv_obj_set_width(s_zone, 128);
    lv_label_set_long_mode(s_zone, LV_LABEL_LONG_SCROLL_CIRCULAR);   /* long names glide by */
    lv_obj_set_style_text_align(s_zone, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_zone, 56, 178);
}

static void page_sound_screen(lv_obj_t *t)
{
    title(t, "Sound & Screen");
    lv_obj_t *l = label(t, &lv_font_montserrat_20, DIM, "Volume");
    lv_obj_set_pos(l, 20, 46);
    s_vol = slider(t, 84, 0, 100, &s_vol_val);
    l = label(t, &lv_font_montserrat_20, DIM, "Brightness");
    lv_obj_set_pos(l, 20, 124);
    s_bright = slider(t, 162, 10, 100, &s_bright_val);
}

static void page_pet(lv_obj_t *t)
{
    title(t, "Pet");
    lv_obj_t *l = label(t, &lv_font_montserrat_14, DIM, "Start over with a new egg.\nMochi will be gone for good.");
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 56);
    lv_obj_t *r = button(t, "New egg...", &lv_font_montserrat_20, DANGER, DARK, 200, 52);
    lv_obj_align(r, LV_ALIGN_TOP_MID, 0, 120);
    lv_obj_add_event_cb(r, on_reset, LV_EVENT_CLICKED, NULL);
}

static lv_obj_t *full_page(lv_obj_t *parent, uint32_t bg, lv_opa_t opa)
{
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_remove_style_all(p);
    lv_obj_set_size(p, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(p, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(p, opa, 0);
    lv_obj_set_scrollable(p, false);
    return p;
}

void ui_settings_create(ui_settings_cb_t cb)
{
    s_cb = cb;
    /* The top layer must never scroll: a panel parked below the screen would make it scrollable,
     * and a vertical drag would then scroll it instead of producing the swipe-down gesture. */
    lv_obj_set_scrollable(lv_layer_top(), false);
    s_panel = full_page(lv_layer_top(), BG, LV_OPA_COVER);
    lv_obj_add_event_cb(s_panel, on_gesture, LV_EVENT_GESTURE, NULL);
    /* LVGL delivers a gesture to the first object WITHOUT the bubble flag: stop it here. */
    lv_obj_set_gesture_bubble(s_panel, false);
    lv_obj_set_hidden(s_panel, true);

    /* Pages side by side, swipe left/right */
    s_tiles = lv_tileview_create(s_panel);
    lv_obj_set_size(s_tiles, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(s_tiles, LV_OPA_TRANSP, 0);
    lv_obj_set_scrollbar_mode(s_tiles, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_event_cb(s_tiles, on_page, LV_EVENT_VALUE_CHANGED, NULL);
    for (int i = 0; i < PAGES; i++) {
        const lv_dir_t dir = i == 0 ? LV_DIR_RIGHT : (i == PAGES - 1 ? LV_DIR_LEFT : LV_DIR_HOR);
        s_tile[i] = lv_tileview_add_tile(s_tiles, (uint8_t)i, 0, dir);
    }
    page_wifi_time(s_tile[0]);
    page_sound_screen(s_tile[1]);
    page_pet(s_tile[2]);

    /* Page dots */
    for (int i = 0; i < PAGES; i++) {
        s_dot[i] = lv_obj_create(s_panel);
        lv_obj_remove_style_all(s_dot[i]);
        lv_obj_set_size(s_dot[i], 8, 8);
        lv_obj_set_style_radius(s_dot[i], 4, 0);
        lv_obj_set_style_bg_opa(s_dot[i], LV_OPA_COVER, 0);
        lv_obj_set_clickable(s_dot[i], false);
    }
    lv_obj_t *dots = lv_obj_create(s_panel);
    lv_obj_remove_style_all(dots);
    lv_obj_set_size(dots, 80, 10);
    lv_obj_align(dots, LV_ALIGN_BOTTOM_MID, 0, -8);
    lv_obj_set_flex_flow(dots, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(dots, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(dots, 6, 0);
    lv_obj_set_clickable(dots, false);
    for (int i = 0; i < PAGES; i++) {
        lv_obj_set_parent(s_dot[i], dots);
    }
    update_dots();

    /* Wi-Fi setup instructions (instead of the pages while setup mode runs) */
    s_setup = full_page(s_panel, BG, LV_OPA_COVER);
    title(s_setup, "Wi-Fi setup");
    s_setup_text = label(s_setup, &lv_font_montserrat_14, TEXT, "");
    lv_label_set_recolor(s_setup_text, true);
    lv_obj_set_pos(s_setup_text, 14, 42);
    lv_obj_t *c = button(s_setup, "Cancel", &lv_font_montserrat_20, BTN, TEXT, 200, 44);
    lv_obj_align(c, LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_obj_add_event_cb(c, on_wifi_cancel, LV_EVENT_CLICKED, NULL);
    lv_obj_set_hidden(s_setup, true);

    /* Reset confirmation */
    s_confirm = full_page(s_panel, DARK, LV_OPA_90);
    lv_obj_t *l = label(s_confirm, &lv_font_montserrat_28, TEXT, "Start over?");
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 36);
    l = label(s_confirm, &lv_font_montserrat_14, DIM, "Mochi will be replaced\nby a new egg.");
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 84);
    lv_obj_t *no = button(s_confirm, "Keep", &lv_font_montserrat_20, BTN, TEXT, 100, 52);
    lv_obj_set_pos(no, 14, 160);
    lv_obj_add_event_cb(no, on_reset_no, LV_EVENT_CLICKED, NULL);
    lv_obj_t *yes = button(s_confirm, "New egg", &lv_font_montserrat_20, DANGER, DARK, 100, 52);
    lv_obj_set_pos(yes, 126, 160);
    lv_obj_add_event_cb(yes, on_reset_yes, LV_EVENT_CLICKED, NULL);
    lv_obj_set_hidden(s_confirm, true);
}

void ui_settings_show(const ui_settings_data_t *d)
{
    if (s_panel == NULL) {
        return;
    }
    lv_obj_set_hidden(s_setup, !d->setup_mode);
    if (d->setup_mode) {
        lv_label_set_text_fmt(s_setup_text,
                              "On your phone:\n\n"
                              "1. Join Wi-Fi  #7FD8BE %s#\n"
                              "2. The page opens by itself\n"
                              "    (or go to #7FD8BE %s#)\n"
                              "3. Choose network, password\n"
                              "    and time zone, then Save",
                              d->setup_ssid, d->setup_ip);
        lv_obj_set_hidden(s_confirm, true);
    } else {
        lv_label_set_text(s_wifi, d->wifi);
        lv_label_set_text(s_clock, d->clock);
        lv_label_set_text(s_date, d->date);
        if (strcmp(lv_label_get_text(s_zone), d->zone) != 0) {
            lv_label_set_text(s_zone, d->zone);   /* only on change: restarting the scroll looks jumpy */
        }
        if (!s_dragging) {
            lv_slider_set_value(s_vol, d->volume, LV_ANIM_OFF);
            lv_label_set_text_fmt(s_vol_val, "%d%%", d->volume);
            lv_slider_set_value(s_bright, d->brightness, LV_ANIM_OFF);
            lv_label_set_text_fmt(s_bright_val, "%d%%", d->brightness);
        }
    }
    lv_obj_set_hidden(s_panel, false);
    lv_obj_move_foreground(s_panel);
}

void ui_settings_hide(void)
{
    if (s_panel != NULL) {
        lv_obj_set_hidden(s_panel, true);
        lv_obj_set_hidden(s_confirm, true);
    }
}

bool ui_settings_is_open(void)
{
    return s_panel != NULL && !lv_obj_is_hidden(s_panel);
}

void ui_settings_set_page(int page)
{
    if (s_tiles != NULL && page >= 0 && page < PAGES) {
        lv_tileview_set_tile_by_index(s_tiles, (uint32_t)page, 0, LV_ANIM_OFF);   /* updates the layout first */
        update_dots();
    }
}
