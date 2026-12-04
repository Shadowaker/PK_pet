#include "ui_demo.h"
#include "ui_face.h"

#define NAME_SHOW_MS 1200

static lv_obj_t *s_name;
static lv_timer_t *s_hide;

static void hide_name(lv_timer_t *t)
{
    (void)t;
    lv_obj_set_hidden(s_name, true);
}

static void on_click(lv_event_t *e)
{
    (void)e;
    const ui_expr_t next = (ui_expr_t)((ui_face_get_expression() + 1) % UI_EXPR_COUNT);
    ui_face_set_expression(next);
    lv_label_set_text(s_name, ui_face_expr_name(next));
    lv_obj_set_hidden(s_name, false);
    lv_timer_reset(s_hide);
    lv_timer_resume(s_hide);
}

void ui_demo_start(void)
{
    lv_obj_t *scr = lv_screen_active();
    s_name = lv_label_create(scr);
    lv_obj_set_style_text_font(s_name, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(s_name, lv_color_hex(0x2B2D42), 0);
    lv_obj_set_style_bg_color(s_name, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(s_name, LV_OPA_70, 0);
    lv_obj_set_style_pad_hor(s_name, 8, 0);
    lv_obj_set_style_radius(s_name, 8, 0);
    lv_obj_align(s_name, LV_ALIGN_BOTTOM_MID, 0, -4);
    lv_obj_set_hidden(s_name, true);

    s_hide = lv_timer_create(hide_name, NAME_SHOW_MS, NULL);
    lv_timer_set_repeat_count(s_hide, -1);
    lv_timer_pause(s_hide);

    lv_obj_set_clickable(scr, true);
    /* SHORT_CLICKED: a quick tap only, so dragging a finger around (eyes follow it) does not cycle */
    lv_obj_add_event_cb(scr, on_click, LV_EVENT_SHORT_CLICKED, NULL);
}
