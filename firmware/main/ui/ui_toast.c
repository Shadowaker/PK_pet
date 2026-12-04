#include "ui_toast.h"
#include "lvgl.h"

static lv_obj_t *s_label;
static lv_timer_t *s_hide;

static void hide(lv_timer_t *t)
{
    (void)t;
    lv_obj_set_hidden(s_label, true);
    lv_timer_pause(s_hide);
}

void ui_toast_show(const char *text, uint32_t ms)
{
    if (s_label == NULL) {
        s_label = lv_label_create(lv_screen_active());
        lv_obj_set_style_text_font(s_label, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(s_label, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_text_align(s_label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_bg_color(s_label, lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_opa(s_label, LV_OPA_70, 0);
        lv_obj_set_style_pad_all(s_label, 5, 0);
        lv_obj_set_style_radius(s_label, 8, 0);
        s_hide = lv_timer_create(hide, ms, NULL);
    }
    lv_label_set_text(s_label, text);
    lv_obj_align(s_label, LV_ALIGN_BOTTOM_MID, 0, -4);
    lv_obj_move_foreground(s_label);
    lv_obj_set_hidden(s_label, false);
    lv_timer_set_period(s_hide, ms);
    lv_timer_reset(s_hide);
    lv_timer_resume(s_hide);
}
