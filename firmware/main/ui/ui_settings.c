#include "ui_settings.h"
#include "lvgl.h"

#include <string.h>

/* Settings: four pages over the face. Like the menu (ui_menu.c), nothing full-screen ever moves
 * (owner, 2026-12-08: the scrolling tileview felt choppy at the panel's frame rate). The panel
 * appears at once; its buttons pop in (soft 3D buttons that squish when pressed) and its sliders
 * grow in; titles and text appear at once. Pages switch on a left/right swipe without scrolling,
 * a pill slides between the page dots, and a swipe down shrinks the controls away and closes.
 * Only size/position animate (no transform or whole-object opacity: those need big layers). */

#define BG       0x23263A
#define TEXT     0xF2F2F7
#define DIM      0xA0A4BC
#define ACCENT   0x7FD8BE
#define DANGER   0xFF6B6B
#define BTN      0x34384F
#define DARK     0x15171F
#define DOT_OFF  0x4A4F6B

#define PAGES    4
#define MAX_ITEMS 14
#define NO_PAGE  (-1)          /* overlay buttons (setup, confirmation): squish, no pop-in */

#define LIP          4
#define PRESS_DROP   2
#define FULL         1000
#define PRESS_SCALE  920
#define CONTENT_SCALE 750
#define POP_MS       260
#define POP_STAGGER  45
#define CLOSE_MS     120
#define CLOSE_STAGGER 15
#define PRESS_MS     70
#define SPRING_MS    180
#define DOT_MS       160

typedef struct {
    lv_obj_t *root;            /* button: transparent holder; slider: the slider itself */
    lv_obj_t *base, *face, *label;
    int32_t x, y, w, h;        /* full-size geometry */
    int32_t scale;             /* per mille */
    int page;                  /* NO_PAGE for overlay buttons */
    bool pressed, is_slider;
} item_t;

static ui_settings_cb_t s_cb;
static lv_obj_t *s_panel, *s_page[PAGES], *s_pill, *s_setup, *s_confirm;
static lv_obj_t *s_wifi, *s_clock, *s_date, *s_zone, *s_vol, *s_vol_val, *s_bright, *s_bright_val, *s_setup_text;
static lv_obj_t *s_version, *s_built, *s_update;
static item_t s_items[MAX_ITEMS];
static item_t *s_upd_btn;
static ui_update_button_t s_upd_mode = UI_UPD_CHECK;
static int s_n_items;
static int s_cur;
static bool s_open;
static bool s_dragging;   /* don't overwrite a slider while the finger is on it */

/* ------------------------------------------------------------------ helpers */

static uint32_t darker(uint32_t c)   /* 70 % brightness: a button's lip */
{
    const uint32_t r = ((c >> 16) & 0xFF) * 7 / 10, g = ((c >> 8) & 0xFF) * 7 / 10, b = (c & 0xFF) * 7 / 10;
    return (r << 16) | (g << 8) | b;
}

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, text);
    return l;
}

static lv_obj_t *rect(lv_obj_t *parent, int32_t w, int32_t h, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, 12, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_clickable(o, false);
    lv_obj_set_scrollable(o, false);
    return o;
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

/* ------------------------------------------------------------------ item geometry + animation */

static void item_apply(item_t *it)
{
    if (it->is_slider) {
        /* grows from the centre; its height stays */
        const int32_t w = it->w * it->scale / FULL;
        lv_obj_set_hidden(it->root, it->scale < 60);
        lv_obj_set_pos(it->root, it->x + (it->w - w) / 2, it->y);
        lv_obj_set_width(it->root, w);
        return;
    }
    const int32_t w = it->w * it->scale / FULL, h = it->h * it->scale / FULL;
    const int32_t lip = LIP * it->scale / FULL;
    lv_obj_set_pos(it->root, it->x + (it->w - w) / 2, it->y + (it->h - h) / 2);
    lv_obj_set_size(it->root, w, h);
    lv_obj_set_size(it->base, w, h);
    lv_obj_set_size(it->face, w, h - lip);
    lv_obj_set_y(it->face, it->pressed ? (lip < PRESS_DROP ? lip : PRESS_DROP) : 0);
    lv_obj_set_hidden(it->label, it->scale < CONTENT_SCALE);   /* text keeps its size */
}

static void anim_scale(void *var, int32_t v)
{
    item_t *it = var;
    it->scale = v < 0 ? 0 : v;
    item_apply(it);
}

static void item_anim(item_t *it, int32_t to, uint32_t ms, uint32_t delay, lv_anim_path_cb_t path,
                      lv_anim_completed_cb_t done)
{
    lv_anim_delete(it, anim_scale);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, it);
    lv_anim_set_exec_cb(&a, anim_scale);
    lv_anim_set_values(&a, it->scale, to);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_delay(&a, delay);
    lv_anim_set_path_cb(&a, path);
    if (done != NULL) {
        lv_anim_set_completed_cb(&a, done);
    }
    lv_anim_start(&a);
}

static void item_set(item_t *it, int32_t scale)
{
    lv_anim_delete(it, anim_scale);
    it->scale = scale;
    item_apply(it);
}

/* Show page p; its controls pop in one after another when animated. */
static void show_page(int p, bool animate)
{
    s_cur = p;
    for (int i = 0; i < PAGES; i++) {
        lv_obj_set_hidden(s_page[i], i != p);
    }
    int n = 0;
    for (int i = 0; i < s_n_items; i++) {
        item_t *it = &s_items[i];
        if (it->page == NO_PAGE) {
            continue;
        }
        it->pressed = false;
        if (it->page == p && animate) {
            item_set(it, 0);
            item_anim(it, FULL, POP_MS, (uint32_t)n++ * POP_STAGGER, lv_anim_path_overshoot, NULL);
        } else {
            item_set(it, it->page == p ? FULL : 0);
        }
    }
    lv_anim_delete(s_pill, NULL);
    const int32_t to = p * 14;
    if (animate) {
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, s_pill);
        lv_anim_set_exec_cb(&a, (lv_anim_exec_xcb_t)lv_obj_set_x);
        lv_anim_set_values(&a, lv_obj_get_x(s_pill), to);
        lv_anim_set_duration(&a, DOT_MS);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_start(&a);
    } else {
        lv_obj_set_x(s_pill, to);
    }
}

/* ------------------------------------------------------------------ events */

static void on_press(lv_event_t *e)
{
    /* Closing: the controls only shrink away (a spring-back would replace the close animation;
     * the last control's one hides the panel - see ui_menu.c on_tile). */
    if (!s_open) {
        return;
    }
    item_t *it = lv_event_get_user_data(e);
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
        it->pressed = true;
        item_anim(it, PRESS_SCALE, PRESS_MS, 0, lv_anim_path_ease_out, NULL);
    } else {
        it->pressed = false;
        item_anim(it, FULL, SPRING_MS, 0, lv_anim_path_overshoot, NULL);
    }
}

static void on_wifi(lv_event_t *e)        { (void)e; emit(UI_SET_WIFI_SETUP, 0); }
static void on_sync(lv_event_t *e)        { (void)e; emit(UI_SET_WIFI_SYNC, 0); }
static void on_wifi_cancel(lv_event_t *e) { (void)e; emit(UI_SET_WIFI_CANCEL, 0); }
static void on_tz_prev(lv_event_t *e)     { (void)e; emit(UI_SET_TZ_PREV, 0); }
static void on_tz_next(lv_event_t *e)     { (void)e; emit(UI_SET_TZ_NEXT, 0); }
static void on_reset(lv_event_t *e)       { (void)e; lv_obj_set_hidden(s_confirm, false); }
static void on_update(lv_event_t *e)
{
    (void)e;
    if (s_upd_mode != UI_UPD_BUSY) {
        emit(UI_SET_UPDATE, 0);
    }
}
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

/* Swipe down: close. Swipe left/right: other page (not over the confirmation or setup screen;
 * sliders keep their drags, see slider()). */
static void on_gesture(lv_event_t *e)
{
    (void)e;
    lv_indev_t *indev = lv_indev_active();
    if (indev == NULL || !s_open || !lv_obj_is_hidden(s_confirm)) {   /* closing: no page switch */
        return;
    }
    const lv_dir_t dir = lv_indev_get_gesture_dir(indev);
    if (dir == LV_DIR_BOTTOM) {
        lv_indev_wait_release(indev);   /* no click on the button the swipe started on */
        ui_settings_hide();
        emit(UI_SET_CLOSE, 0);
    } else if (lv_obj_is_hidden(s_setup) &&
               ((dir == LV_DIR_LEFT && s_cur < PAGES - 1) || (dir == LV_DIR_RIGHT && s_cur > 0))) {
        lv_indev_wait_release(indev);
        show_page(s_cur + (dir == LV_DIR_LEFT ? 1 : -1), true);
    }
}

/* ------------------------------------------------------------------ building blocks */

static item_t *new_item(int page)
{
    if (s_n_items >= MAX_ITEMS) {
        return NULL;
    }
    item_t *it = &s_items[s_n_items++];
    memset(it, 0, sizeof(*it));
    it->page = page;
    it->scale = FULL;
    return it;
}

/* Soft 3D button at (x, y): darker lip under the face; squishes when pressed. Returns the object
 * to attach the CLICKED handler to. */
static lv_obj_t *button(lv_obj_t *parent, int page, const char *text, const lv_font_t *font, uint32_t bg,
                        uint32_t fg, int32_t x, int32_t y, int32_t w, int32_t h)
{
    item_t *it = new_item(page);
    lv_obj_t *root = lv_obj_create(parent);
    lv_obj_remove_style_all(root);
    lv_obj_set_scrollable(root, false);
    if (it == NULL) {   /* out of item slots: a plain button (doesn't happen with MAX_ITEMS) */
        lv_obj_set_pos(root, x, y);
        lv_obj_set_size(root, w, h);
        lv_obj_center(label(rect(root, w, h, bg), font, fg, text));
        return root;
    }
    it->root = root;
    it->x = x;
    it->y = y;
    it->w = w;
    it->h = h;
    it->base = rect(root, w, h, darker(bg));
    it->face = rect(root, w, h - LIP, bg);
    it->label = label(it->face, font, fg, text);
    lv_obj_center(it->label);
    lv_obj_add_event_cb(root, on_press, LV_EVENT_PRESSED, it);
    lv_obj_add_event_cb(root, on_press, LV_EVENT_RELEASED, it);
    lv_obj_add_event_cb(root, on_press, LV_EVENT_PRESS_LOST, it);
    item_apply(it);
    return root;
}

/* New text and colours for an existing button (the Updates button changes with the state). */
static void button_restyle(item_t *it, const char *text, uint32_t bg, uint32_t fg)
{
    if (strcmp(lv_label_get_text(it->label), text) != 0) {
        lv_label_set_text(it->label, text);
    }
    lv_obj_set_style_bg_color(it->base, lv_color_hex(darker(bg)), 0);
    lv_obj_set_style_bg_color(it->face, lv_color_hex(bg), 0);
    lv_obj_set_style_text_color(it->label, lv_color_hex(fg), 0);
}

static lv_obj_t *slider(lv_obj_t *parent, int page, int y, int min, int max, lv_obj_t **value_label)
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
    lv_obj_set_gesture_bubble(s, false);   /* dragging the slider moves it, not the page */
    lv_obj_add_event_cb(s, on_slider, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s, on_slider, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(s, on_slider, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s, on_slider, LV_EVENT_RELEASED, NULL);
    *value_label = label(parent, &lv_font_montserrat_20, TEXT, "");
    lv_obj_set_pos(*value_label, 180, y - 4);
    item_t *it = new_item(page);
    if (it != NULL) {
        it->root = s;
        it->is_slider = true;
        it->x = 20;
        it->y = y;
        it->w = 150;
        it->h = 16;
    }
    return s;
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

/* ------------------------------------------------------------------ pages */

static void page_wifi_time(lv_obj_t *t)
{
    title(t, "Wi-Fi & Time");
    s_wifi = label(t, &lv_font_montserrat_14, TEXT, "");
    lv_obj_set_size(s_wifi, 216, 18);
    lv_label_set_long_mode(s_wifi, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_wifi, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_wifi, LV_ALIGN_TOP_MID, 0, 38);
    lv_obj_t *w = button(t, 0, "Set up Wi-Fi", &lv_font_montserrat_14, BTN, ACCENT, 12, 60, 104, 40);
    lv_obj_add_event_cb(w, on_wifi, LV_EVENT_CLICKED, NULL);
    lv_obj_t *sy = button(t, 0, LV_SYMBOL_REFRESH " Sync now", &lv_font_montserrat_14, BTN, ACCENT, 124, 60, 104, 40);
    lv_obj_add_event_cb(sy, on_sync, LV_EVENT_CLICKED, NULL);

    s_clock = label(t, &lv_font_montserrat_28, TEXT, "");
    lv_obj_align(s_clock, LV_ALIGN_TOP_MID, 0, 108);
    s_date = label(t, &lv_font_montserrat_14, DIM, "");
    lv_obj_align(s_date, LV_ALIGN_TOP_MID, 0, 142);

    lv_obj_t *prev = button(t, 0, LV_SYMBOL_LEFT, &lv_font_montserrat_20, BTN, TEXT, 12, 166, 40, 40);
    lv_obj_add_event_cb(prev, on_tz_prev, LV_EVENT_CLICKED, NULL);
    lv_obj_t *next = button(t, 0, LV_SYMBOL_RIGHT, &lv_font_montserrat_20, BTN, TEXT, 188, 166, 40, 40);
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
    s_vol = slider(t, 1, 84, 0, 100, &s_vol_val);
    l = label(t, &lv_font_montserrat_20, DIM, "Brightness");
    lv_obj_set_pos(l, 20, 124);
    s_bright = slider(t, 1, 162, 10, 100, &s_bright_val);
}

static void page_pet(lv_obj_t *t)
{
    title(t, "Pet");
    lv_obj_t *l = label(t, &lv_font_montserrat_14, DIM, "Start over with a new egg.\nMochi will be gone for good.");
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 56);
    lv_obj_t *r = button(t, 2, "New egg...", &lv_font_montserrat_20, DANGER, DARK, 20, 120, 200, 52);
    lv_obj_add_event_cb(r, on_reset, LV_EVENT_CLICKED, NULL);
}

static void page_updates(lv_obj_t *t)
{
    title(t, "Updates");
    s_version = label(t, &lv_font_montserrat_28, TEXT, "");
    lv_obj_align(s_version, LV_ALIGN_TOP_MID, 0, 40);
    s_built = label(t, &lv_font_montserrat_14, DIM, "");
    lv_obj_align(s_built, LV_ALIGN_TOP_MID, 0, 74);
    s_update = label(t, &lv_font_montserrat_14, TEXT, "");
    lv_obj_set_width(s_update, 216);
    lv_label_set_long_mode(s_update, LV_LABEL_LONG_DOT);
    lv_obj_set_height(s_update, 3 * 17);
    lv_obj_set_style_text_align(s_update, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_update, LV_ALIGN_TOP_MID, 0, 102);
    lv_obj_t *b = button(t, 3, "Check for update", &lv_font_montserrat_20, BTN, ACCENT, 20, 160, 200, 48);
    lv_obj_add_event_cb(b, on_update, LV_EVENT_CLICKED, NULL);
    s_upd_btn = &s_items[s_n_items - 1];
}

/* ------------------------------------------------------------------ create */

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

    for (int i = 0; i < PAGES; i++) {
        s_page[i] = full_page(s_panel, BG, LV_OPA_TRANSP);
    }
    page_wifi_time(s_page[0]);
    page_sound_screen(s_page[1]);
    page_pet(s_page[2]);
    page_updates(s_page[3]);

    /* Page dots, and a pill that slides to the current one */
    lv_obj_t *dots = lv_obj_create(s_panel);
    lv_obj_remove_style_all(dots);
    lv_obj_set_size(dots, 8 + 14 * (PAGES - 1) + 10, 8);
    lv_obj_align(dots, LV_ALIGN_BOTTOM_MID, 0, -8);
    lv_obj_set_clickable(dots, false);
    lv_obj_set_scrollable(dots, false);
    for (int i = 0; i < PAGES; i++) {
        lv_obj_t *d = rect(dots, 8, 8, DOT_OFF);
        lv_obj_set_style_radius(d, 4, 0);
        lv_obj_set_pos(d, 5 + i * 14, 0);
    }
    s_pill = rect(dots, 18, 8, ACCENT);
    lv_obj_set_style_radius(s_pill, 4, 0);

    /* Wi-Fi setup instructions (instead of the pages while setup mode runs) */
    s_setup = full_page(s_panel, BG, LV_OPA_COVER);
    title(s_setup, "Wi-Fi setup");
    s_setup_text = label(s_setup, &lv_font_montserrat_14, TEXT, "");
    lv_label_set_recolor(s_setup_text, true);
    lv_obj_set_pos(s_setup_text, 14, 42);
    lv_obj_t *c = button(s_setup, NO_PAGE, "Cancel", &lv_font_montserrat_20, BTN, TEXT, 20, 186, 200, 44);
    lv_obj_add_event_cb(c, on_wifi_cancel, LV_EVENT_CLICKED, NULL);
    lv_obj_set_hidden(s_setup, true);

    /* Reset confirmation */
    s_confirm = full_page(s_panel, DARK, LV_OPA_90);
    lv_obj_t *l = label(s_confirm, &lv_font_montserrat_28, TEXT, "Start over?");
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 36);
    l = label(s_confirm, &lv_font_montserrat_14, DIM, "Mochi will be replaced\nby a new egg.");
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 84);
    lv_obj_t *no = button(s_confirm, NO_PAGE, "Keep", &lv_font_montserrat_20, BTN, TEXT, 14, 160, 100, 52);
    lv_obj_add_event_cb(no, on_reset_no, LV_EVENT_CLICKED, NULL);
    lv_obj_t *yes = button(s_confirm, NO_PAGE, "New egg", &lv_font_montserrat_20, DANGER, DARK, 126, 160, 100, 52);
    lv_obj_add_event_cb(yes, on_reset_yes, LV_EVENT_CLICKED, NULL);
    lv_obj_set_hidden(s_confirm, true);

    show_page(0, false);
}

/* ------------------------------------------------------------------ public */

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
        lv_label_set_text(s_version, d->version != NULL ? d->version : "");
        lv_label_set_text_fmt(s_built, "built %s", d->built != NULL ? d->built : "?");
        lv_label_set_text(s_update, d->update != NULL ? d->update : "");
        s_upd_mode = d->update_button;
        const char *bt = d->update_button_text != NULL ? d->update_button_text : "";
        switch (d->update_button) {
        case UI_UPD_INSTALL: button_restyle(s_upd_btn, bt, ACCENT, DARK); break;
        case UI_UPD_BUSY:    button_restyle(s_upd_btn, bt, BTN, DIM); break;
        default:             button_restyle(s_upd_btn, "Check for update", BTN, ACCENT); break;
        }
        if (!s_dragging) {
            lv_slider_set_value(s_vol, d->volume, LV_ANIM_OFF);
            lv_label_set_text_fmt(s_vol_val, "%d%%", d->volume);
            lv_slider_set_value(s_bright, d->brightness, LV_ANIM_OFF);
            lv_label_set_text_fmt(s_bright_val, "%d%%", d->brightness);
        }
    }
    if (!s_open) {
        /* Opening (refreshes while open don't animate): the controls pop in. */
        s_open = true;
        lv_obj_set_hidden(s_panel, false);
        lv_obj_move_foreground(s_panel);
        show_page(s_cur, !d->setup_mode);
    }
}

static void closed_done(lv_anim_t *a)
{
    (void)a;
    if (!s_open) {
        lv_obj_set_hidden(s_panel, true);
        lv_obj_set_hidden(s_confirm, true);
    }
}

void ui_settings_hide(void)
{
    if (s_panel == NULL || !s_open) {
        return;
    }
    s_open = false;
    /* Over the setup or confirmation screen: just go. On a page: its controls shrink away. */
    if (!lv_obj_is_hidden(s_setup) || !lv_obj_is_hidden(s_confirm)) {
        lv_obj_set_hidden(s_panel, true);
        lv_obj_set_hidden(s_confirm, true);
        return;
    }
    item_t *last = NULL;
    for (int i = 0; i < s_n_items; i++) {
        if (s_items[i].page == s_cur) {
            last = &s_items[i];
        }
    }
    if (last == NULL) {
        lv_obj_set_hidden(s_panel, true);
        return;
    }
    int n = 0;
    for (int i = 0; i < s_n_items; i++) {
        item_t *it = &s_items[i];
        if (it->page == s_cur) {
            it->pressed = false;
            item_anim(it, 0, CLOSE_MS, (uint32_t)n++ * CLOSE_STAGGER, lv_anim_path_ease_in,
                      it == last ? closed_done : NULL);
        }
    }
}

bool ui_settings_is_open(void)
{
    return s_open;
}

void ui_settings_set_page(int page)
{
    if (s_panel != NULL && page >= 0 && page < PAGES) {
        show_page(page, false);
    }
}
