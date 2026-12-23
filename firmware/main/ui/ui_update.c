#include "ui_update.h"
#include "lvgl.h"

/* Same palette as the settings (ui_settings.c). Nothing big moves: only the bar fills. */
#define BG       0x23263A
#define TEXT     0xF2F2F7
#define DIM      0xA0A4BC
#define ACCENT   0x7FD8BE
#define DANGER   0xFF6B6B
#define BTN      0x34384F

static lv_obj_t *s_root, *s_title, *s_versions, *s_icon, *s_pct, *s_bar, *s_line, *s_hint;

static lv_obj_t *text(lv_obj_t *parent, const lv_font_t *font, uint32_t color, int32_t y)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(l, 220);
    lv_label_set_text(l, "");
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
    return l;
}

void ui_update_create(void)
{
    s_root = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(s_root, lv_color_hex(BG), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(s_root, false);
    /* Clickable and no gesture bubbling: taps and swipes stop here instead of reaching the face. */
    lv_obj_set_clickable(s_root, true);
    lv_obj_set_gesture_bubble(s_root, false);

    s_title = text(s_root, &lv_font_montserrat_20, ACCENT, 16);
    s_versions = text(s_root, &lv_font_montserrat_20, TEXT, 48);
    s_icon = text(s_root, &lv_font_montserrat_28, ACCENT, 88);
    s_pct = text(s_root, &lv_font_montserrat_28, TEXT, 88);

    s_bar = lv_bar_create(s_root);
    lv_obj_set_size(s_bar, 196, 16);
    lv_obj_align(s_bar, LV_ALIGN_TOP_MID, 0, 132);
    lv_bar_set_range(s_bar, 0, 100);
    lv_obj_set_style_bg_color(s_bar, lv_color_hex(BTN), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_bar, lv_color_hex(ACCENT), LV_PART_INDICATOR);
    lv_obj_set_style_radius(s_bar, 8, LV_PART_MAIN);
    lv_obj_set_style_radius(s_bar, 8, LV_PART_INDICATOR);
    lv_obj_set_style_anim_duration(s_bar, 300, LV_PART_MAIN);

    s_line = text(s_root, &lv_font_montserrat_14, TEXT, 160);
    s_hint = text(s_root, &lv_font_montserrat_14, DIM, 206);
    lv_obj_set_hidden(s_root, true);
}

void ui_update_show(const char *from, const char *to)
{
    if (s_root == NULL) {
        return;
    }
    lv_label_set_text(s_title, "Updating");
    lv_obj_set_style_text_color(s_title, lv_color_hex(ACCENT), 0);
    lv_label_set_text_fmt(s_versions, "%s  " LV_SYMBOL_RIGHT "  %s", from, to);
    lv_bar_set_value(s_bar, 0, LV_ANIM_OFF);
    lv_obj_set_hidden(s_bar, false);
    lv_label_set_text(s_hint, "Please don't switch me off");
    ui_update_progress(-1, "Connecting to Wi-Fi...");
    lv_obj_set_hidden(s_root, false);
    lv_obj_move_foreground(s_root);
}

void ui_update_progress(int percent, const char *line)
{
    if (s_root == NULL) {
        return;
    }
    const bool started = percent >= 0;
    lv_obj_set_hidden(s_icon, started);
    lv_obj_set_hidden(s_pct, !started);
    lv_label_set_text(s_icon, LV_SYMBOL_DOWNLOAD);
    lv_obj_set_style_text_color(s_icon, lv_color_hex(ACCENT), 0);
    if (started) {
        lv_label_set_text_fmt(s_pct, "%d%%", percent > 100 ? 100 : percent);
        lv_bar_set_value(s_bar, percent, LV_ANIM_ON);
    }
    lv_label_set_text(s_line, line);
}

void ui_update_result(bool ok, const char *line)
{
    if (s_root == NULL) {
        return;
    }
    lv_obj_set_hidden(s_pct, true);
    lv_obj_set_hidden(s_icon, false);
    lv_label_set_text(s_icon, ok ? LV_SYMBOL_OK : LV_SYMBOL_CLOSE);
    lv_obj_set_style_text_color(s_icon, lv_color_hex(ok ? ACCENT : DANGER), 0);
    if (ok) {
        lv_bar_set_value(s_bar, 100, LV_ANIM_ON);
    } else {
        lv_label_set_text(s_title, "Update failed");
        lv_obj_set_style_text_color(s_title, lv_color_hex(DANGER), 0);
        lv_obj_set_hidden(s_bar, true);
    }
    lv_label_set_text(s_line, line);
    lv_label_set_text(s_hint, ok ? "See you in a moment!" : "");
}

void ui_update_hide(void)
{
    if (s_root != NULL) {
        lv_obj_set_hidden(s_root, true);
    }
}

bool ui_update_is_shown(void)
{
    return s_root != NULL && !lv_obj_is_hidden(s_root);
}
