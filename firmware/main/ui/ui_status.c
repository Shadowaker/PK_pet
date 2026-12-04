#include "ui_status.h"
#include "lvgl.h"

static lv_obj_t *s_batt;

void ui_status_create(void)
{
    s_batt = lv_label_create(lv_screen_active());
    lv_obj_set_style_text_font(s_batt, &lv_font_montserrat_14, 0);
    lv_obj_align(s_batt, LV_ALIGN_TOP_RIGHT, -8, 4);
    lv_obj_set_clickable(s_batt, false);
    lv_obj_set_hidden(s_batt, true);
}

void ui_status_battery(int percent, bool charging, int low)
{
    if (s_batt == NULL) {
        return;
    }
    lv_obj_set_hidden(s_batt, percent < 0 && !charging);
    if (percent < 0 && !charging) {
        return;
    }
    const char *sym = percent <= 10   ? LV_SYMBOL_BATTERY_EMPTY
                      : percent <= 35 ? LV_SYMBOL_BATTERY_1
                      : percent <= 60 ? LV_SYMBOL_BATTERY_2
                      : percent <= 85 ? LV_SYMBOL_BATTERY_3
                                      : LV_SYMBOL_BATTERY_FULL;
    if (charging) {
        lv_label_set_text_fmt(s_batt, LV_SYMBOL_CHARGE " %s", sym);
        lv_obj_set_style_text_color(s_batt, lv_color_hex(0x7FD8BE), 0);
    } else {
        lv_label_set_text_fmt(s_batt, "%s %d%%", sym, percent);
        lv_obj_set_style_text_color(s_batt, lv_color_hex(percent <= low ? 0xFF6B6B : 0xA0A4BC), 0);
    }
    lv_obj_align(s_batt, LV_ALIGN_TOP_RIGHT, -8, 4);
}
