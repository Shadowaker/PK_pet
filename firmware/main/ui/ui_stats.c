#include "ui_stats.h"
#include "lvgl.h"

#include <stdio.h>

#define BG       0x23263A
#define TEXT     0xF2F2F7
#define DIM      0xA0A4BC
#define BAR_BG   0x34384F

enum { ROWS = 5 };

static lv_obj_t *s_panel, *s_title, *s_sub, *s_bar[ROWS], *s_val[ROWS], *s_poop, *s_batt;
static ui_stats_closed_cb_t s_on_closed;

static void on_click(lv_event_t *e)
{
    (void)e;
    ui_stats_hide();
    if (s_on_closed != NULL) {
        s_on_closed();
    }
}

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, "");
    return l;
}

void ui_stats_create(ui_stats_closed_cb_t on_closed)
{
    static const char *const names[ROWS] = { "Food", "Fun", "Energy", "Clean", "Health" };
    s_on_closed = on_closed;

    s_panel = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_panel);
    lv_obj_set_size(s_panel, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(s_panel, lv_color_hex(BG), 0);
    lv_obj_set_style_bg_opa(s_panel, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(s_panel, false);
    lv_obj_add_event_cb(s_panel, on_click, LV_EVENT_CLICKED, NULL);
    lv_obj_set_hidden(s_panel, true);

    s_title = label(s_panel, &lv_font_montserrat_20, TEXT);
    lv_obj_align(s_title, LV_ALIGN_TOP_MID, 0, 10);
    s_sub = label(s_panel, &lv_font_montserrat_14, DIM);
    lv_obj_align(s_sub, LV_ALIGN_TOP_MID, 0, 36);

    for (int i = 0; i < ROWS; i++) {
        const int y = 64 + i * 30;
        lv_obj_t *n = label(s_panel, &lv_font_montserrat_14, TEXT);
        lv_label_set_text(n, names[i]);
        lv_obj_set_pos(n, 14, y);

        s_bar[i] = lv_bar_create(s_panel);
        lv_obj_remove_style_all(s_bar[i]);
        lv_obj_set_size(s_bar[i], 112, 12);
        lv_obj_set_pos(s_bar[i], 76, y + 3);
        lv_obj_set_style_bg_color(s_bar[i], lv_color_hex(BAR_BG), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(s_bar[i], LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_radius(s_bar[i], 6, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(s_bar[i], LV_OPA_COVER, LV_PART_INDICATOR);
        lv_obj_set_style_radius(s_bar[i], 6, LV_PART_INDICATOR);
        lv_bar_set_range(s_bar[i], 0, 100);
        lv_obj_set_clickable(s_bar[i], false);

        s_val[i] = label(s_panel, &lv_font_montserrat_14, TEXT);
        lv_obj_set_pos(s_val[i], 196, y);
    }
    s_batt = label(s_panel, &lv_font_montserrat_14, DIM);
    lv_obj_align(s_batt, LV_ALIGN_TOP_RIGHT, -8, 12);
    s_poop = label(s_panel, &lv_font_montserrat_14, 0xFFA94D);
    lv_obj_align(s_poop, LV_ALIGN_BOTTOM_MID, 0, -10);
}

void ui_stats_show(const ui_stats_data_t *d)
{
    if (s_panel == NULL) {
        return;
    }
    lv_label_set_text(s_title, d->name);
    const uint32_t days = d->age_minutes / 1440, hours = d->age_minutes / 60 % 24, mins = d->age_minutes % 60;
    if (days > 0) {
        lv_label_set_text_fmt(s_sub, "%s  -  %lud %luh  -  %s", d->stage, (unsigned long)days, (unsigned long)hours,
                              d->mood);
    } else {
        lv_label_set_text_fmt(s_sub, "%s  -  %luh %02lum  -  %s", d->stage, (unsigned long)hours, (unsigned long)mins,
                              d->mood);
    }
    const int v[ROWS] = { d->food, d->fun, d->energy, d->clean, d->health };
    for (int i = 0; i < ROWS; i++) {
        const uint32_t c = v[i] < 25 ? 0xFF6B6B : (v[i] < 50 ? 0xFFD166 : 0x7FD8BE);
        lv_obj_set_style_bg_color(s_bar[i], lv_color_hex(c), LV_PART_INDICATOR);
        lv_bar_set_value(s_bar[i], v[i], LV_ANIM_OFF);
        lv_label_set_text_fmt(s_val[i], "%d", v[i]);
    }
    if (d->poop > 0) {
        lv_label_set_text_fmt(s_poop, "%d poop%s to clean!", d->poop, d->poop > 1 ? "s" : "");
    } else {
        lv_label_set_text(s_poop, d->asleep ? "sleeping..." : "");
    }
    if (d->battery >= 0) {
        lv_label_set_text_fmt(s_batt, "%s%d%%", d->charging ? LV_SYMBOL_CHARGE : "", d->battery);
    } else {
        lv_label_set_text(s_batt, "");
    }
    lv_obj_align(s_batt, LV_ALIGN_TOP_RIGHT, -8, 12);
    lv_obj_set_hidden(s_panel, false);
    lv_obj_move_foreground(s_panel);
}

void ui_stats_hide(void)
{
    if (s_panel != NULL) {
        lv_obj_set_hidden(s_panel, true);
    }
}

bool ui_stats_is_open(void)
{
    return s_panel != NULL && !lv_obj_is_hidden(s_panel);
}
