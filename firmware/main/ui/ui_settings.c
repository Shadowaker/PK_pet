#include "ui_settings.h"
#include "lvgl.h"

#define BG       0x23263A
#define TEXT     0xF2F2F7
#define DIM      0xA0A4BC
#define ACCENT   0x7FD8BE
#define DANGER   0xFF6B6B
#define BTN      0x34384F

static ui_settings_cb_t s_cb;
static lv_obj_t *s_panel, *s_main, *s_setup, *s_confirm;
static lv_obj_t *s_wifi, *s_clock, *s_vol, *s_bright, *s_setup_text;
static bool s_dragging;   /* don't overwrite a slider while the finger is on it */

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, text);
    return l;
}

static lv_obj_t *button(lv_obj_t *parent, const char *text, uint32_t bg, uint32_t fg, int w, int h)
{
    lv_obj_t *b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_70, LV_STATE_PRESSED);
    lv_obj_set_scrollable(b, false);
    lv_obj_t *l = label(b, &lv_font_montserrat_14, fg, text);
    lv_obj_center(l);
    return b;
}

static lv_obj_t *page(void)
{
    lv_obj_t *p = lv_obj_create(s_panel);
    lv_obj_remove_style_all(p);
    lv_obj_set_size(p, lv_pct(100), lv_pct(100));
    lv_obj_set_scrollable(p, false);
    return p;
}

static void emit(ui_settings_action_t a, int v)
{
    if (s_cb != NULL) {
        s_cb(a, v);
    }
}

static void on_close(lv_event_t *e)        { (void)e; ui_settings_hide(); emit(UI_SET_CLOSE, 0); }
static void on_wifi(lv_event_t *e)         { (void)e; emit(UI_SET_WIFI_SETUP, 0); }
static void on_wifi_cancel(lv_event_t *e)  { (void)e; emit(UI_SET_WIFI_CANCEL, 0); }
static void on_reset(lv_event_t *e)        { (void)e; lv_obj_set_hidden(s_confirm, false); }
static void on_reset_no(lv_event_t *e)     { (void)e; lv_obj_set_hidden(s_confirm, true); }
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
    s_dragging = code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING;
    if (code == LV_EVENT_RELEASED) {
        emit(sl == s_vol ? UI_SET_VOLUME : UI_SET_BRIGHTNESS, (int)lv_slider_get_value(sl));
    }
}

static lv_obj_t *slider(lv_obj_t *parent, int y, int min, int max)
{
    lv_obj_t *s = lv_slider_create(parent);
    lv_obj_set_size(s, 120, 10);
    lv_obj_set_pos(s, 100, y + 5);
    lv_slider_set_range(s, min, max);
    lv_obj_set_style_bg_color(s, lv_color_hex(BTN), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s, lv_color_hex(ACCENT), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, lv_color_hex(TEXT), LV_PART_KNOB);
    lv_obj_set_style_pad_all(s, 5, LV_PART_KNOB);
    lv_obj_add_event_cb(s, on_slider, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s, on_slider, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(s, on_slider, LV_EVENT_RELEASED, NULL);
    return s;
}

void ui_settings_create(ui_settings_cb_t cb)
{
    s_cb = cb;
    s_panel = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_panel);
    lv_obj_set_size(s_panel, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(s_panel, lv_color_hex(BG), 0);
    lv_obj_set_style_bg_opa(s_panel, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(s_panel, false);
    lv_obj_set_hidden(s_panel, true);

    /* --- main page */
    s_main = page();
    lv_obj_t *t = label(s_main, &lv_font_montserrat_20, TEXT, "Settings");
    lv_obj_set_pos(t, 12, 8);
    lv_obj_t *x = button(s_main, "Done", ACCENT, 0x15171F, 76, 32);
    lv_obj_set_pos(x, 156, 4);
    lv_obj_set_ext_click_area(x, 10);   /* easier to hit than it looks */
    lv_obj_add_event_cb(x, on_close, LV_EVENT_CLICKED, NULL);

    lv_obj_t *l = label(s_main, &lv_font_montserrat_14, DIM, "Wi-Fi");
    lv_obj_set_pos(l, 12, 44);
    s_wifi = label(s_main, &lv_font_montserrat_14, TEXT, "");
    lv_obj_set_size(s_wifi, 150, 18);   /* fixed height: one line, "..." if too long */
    lv_label_set_long_mode(s_wifi, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(s_wifi, 12, 62);
    lv_obj_t *w = button(s_main, "Set up", BTN, ACCENT, 62, 28);
    lv_obj_set_pos(w, 168, 48);
    lv_obj_add_event_cb(w, on_wifi, LV_EVENT_CLICKED, NULL);

    l = label(s_main, &lv_font_montserrat_14, DIM, "Time");
    lv_obj_set_pos(l, 12, 90);
    s_clock = label(s_main, &lv_font_montserrat_14, TEXT, "");
    lv_obj_set_size(s_clock, 216, 18);
    lv_label_set_long_mode(s_clock, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(s_clock, 12, 108);

    l = label(s_main, &lv_font_montserrat_14, DIM, "Volume");
    lv_obj_set_pos(l, 12, 136);
    s_vol = slider(s_main, 136, 0, 100);
    l = label(s_main, &lv_font_montserrat_14, DIM, "Brightness");
    lv_obj_set_pos(l, 12, 166);
    s_bright = slider(s_main, 166, 10, 100);

    lv_obj_t *r = button(s_main, "Reset pet...", BTN, DANGER, 216, 30);
    lv_obj_set_pos(r, 12, 200);
    lv_obj_add_event_cb(r, on_reset, LV_EVENT_CLICKED, NULL);

    /* --- Wi-Fi setup page */
    s_setup = page();
    t = label(s_setup, &lv_font_montserrat_20, ACCENT, "Wi-Fi setup");
    lv_obj_set_pos(t, 12, 8);
    s_setup_text = label(s_setup, &lv_font_montserrat_14, TEXT, "");
    lv_obj_set_width(s_setup_text, 216);
    lv_label_set_long_mode(s_setup_text, LV_LABEL_LONG_CLIP);
    lv_label_set_recolor(s_setup_text, true);   /* #RRGGBB text# highlights */
    lv_obj_set_pos(s_setup_text, 12, 42);
    lv_obj_t *c = button(s_setup, "Cancel", BTN, TEXT, 216, 30);
    lv_obj_set_pos(c, 12, 200);
    lv_obj_add_event_cb(c, on_wifi_cancel, LV_EVENT_CLICKED, NULL);
    lv_obj_set_hidden(s_setup, true);

    /* --- reset confirmation (over the main page) */
    s_confirm = lv_obj_create(s_panel);
    lv_obj_remove_style_all(s_confirm);
    lv_obj_set_size(s_confirm, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(s_confirm, lv_color_hex(0x15171F), 0);
    lv_obj_set_style_bg_opa(s_confirm, LV_OPA_90, 0);
    lv_obj_set_scrollable(s_confirm, false);
    l = label(s_confirm, &lv_font_montserrat_20, TEXT, "Start over?");
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 40);
    l = label(s_confirm, &lv_font_montserrat_14, DIM, "Mochi will be replaced\nby a new egg.");
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 80);
    lv_obj_t *no = button(s_confirm, "Keep Mochi", BTN, TEXT, 104, 36);
    lv_obj_set_pos(no, 12, 170);
    lv_obj_add_event_cb(no, on_reset_no, LV_EVENT_CLICKED, NULL);
    lv_obj_t *yes = button(s_confirm, "New egg", DANGER, 0x15171F, 104, 36);
    lv_obj_set_pos(yes, 124, 170);
    lv_obj_add_event_cb(yes, on_reset_yes, LV_EVENT_CLICKED, NULL);
    lv_obj_set_hidden(s_confirm, true);
}

void ui_settings_show(const ui_settings_data_t *d)
{
    if (s_panel == NULL) {
        return;
    }
    lv_obj_set_hidden(s_main, d->setup_mode);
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
        if (!s_dragging) {
            lv_slider_set_value(s_vol, d->volume, LV_ANIM_OFF);
            lv_slider_set_value(s_bright, d->brightness, LV_ANIM_OFF);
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
