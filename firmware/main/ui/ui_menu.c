#include "ui_menu.h"

/* Full-screen action menu: two pages of 2 x 2 tiles (owner, 2026-12-08). Page 1 = everyday care,
 * page 2 = the rest. Always opens on page 1.
 *
 * Built to look lively at a low frame rate: nothing full-screen ever moves (a full 240 x 240
 * frame is ~25 ms of SPI alone). The background appears at once and only the small tiles
 * animate: they pop in one after another, squish when pressed, and shrink away on close. Pages
 * switch on a swipe without scrolling the screen. Only size/position change (no transform or
 * whole-object opacity: those need big LVGL layers, see the Phase 5 crash notes). */

#define PAGES        2
#define PER_PAGE     4
#define PANEL_BG     0x23263A
#define TILE_TEXT    0x15171F
#define DOT_ON       0x7FD8BE
#define DOT_OFF      0x4A4F6B
#define MARGIN       12
#define GAP          8
#define TILE_TOP     14
#define TILE_H       86
#define LIP          5        /* darker band under the tile face: a soft 3D button */
#define PRESS_DROP   2        /* the face sinks this much while pressed */

#define FULL         1000     /* tile scale, per mille */
#define PRESS_SCALE  920
#define CONTENT_SCALE 750     /* icon + label appear from this size on */
#define POP_MS       260
#define POP_STAGGER  50
#define CLOSE_MS     120
#define CLOSE_STAGGER 20
#define PRESS_MS     70
#define SPRING_MS    180
#define DOT_MS       160

typedef struct {
    lv_obj_t *root, *base, *face;
    lv_obj_t *icon, *label;   /* hidden while the tile is small (pop-in / close) */
    ui_menu_item_t item;
    int32_t x, y, w, h;       /* full-size geometry */
    int32_t scale;            /* per mille of full size */
    bool pressed;
} tile_t;

static lv_obj_t *s_panel, *s_pill;
static tile_t s_tile[PAGES][PER_PAGE];
static lv_obj_t *s_sleep_label, *s_moon_cover, *s_moon;
static int s_page;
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

/* ------------------------------------------------------------------ small drawing helpers */

/* 0xRRGGBB at 70 % brightness: the tile's lip */
static uint32_t darker(uint32_t c)
{
    const uint32_t r = ((c >> 16) & 0xFF) * 7 / 10, g = ((c >> 8) & 0xFF) * 7 / 10, b = (c & 0xFF) * 7 / 10;
    return (r << 16) | (g << 8) | b;
}

static lv_obj_t *blob(lv_obj_t *parent, int32_t w, int32_t h, int32_t radius, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_clickable(o, false);
    lv_obj_set_scrollable(o, false);
    return o;
}

static lv_obj_t *dot(lv_obj_t *parent, int32_t d, uint32_t color, int32_t x, int32_t y)
{
    lv_obj_t *o = blob(parent, d, d, LV_RADIUS_CIRCLE, color);
    lv_obj_set_pos(o, x, y);
    return o;
}

static lv_obj_t *ring(lv_obj_t *parent, int32_t d, uint32_t color, int32_t x, int32_t y)
{
    lv_obj_t *o = dot(parent, d, color, x, y);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_border_width(o, 3, 0);
    return o;
}

static lv_obj_t *bar(lv_obj_t *parent, int32_t w, int32_t h, uint32_t color, int32_t x, int32_t y)
{
    lv_obj_t *o = blob(parent, w, h, 2, color);
    lv_obj_set_pos(o, x, y);
    return o;
}

/* ------------------------------------------------------------------ icons (36 x 36) */

#define ICON 36
#define INK  TILE_TEXT
#define WHITE 0xFFFFFF

static void icon_draw(lv_obj_t *box, ui_menu_item_t item, uint32_t tile_color)
{
    switch (item) {
    case UI_MENU_FEED:      /* cookie with chocolate chips */
        dot(box, 32, 0xC98A4B, 2, 2);
        dot(box, 6, 0x5A3A1E, 10, 9);
        dot(box, 5, 0x5A3A1E, 21, 13);
        dot(box, 6, 0x5A3A1E, 13, 21);
        dot(box, 4, 0x5A3A1E, 23, 24);
        break;
    case UI_MENU_PLAY:      /* bouncy ball */
        dot(box, 30, WHITE, 3, 3);
        dot(box, 10, tile_color, 8, 9);
        dot(box, 7, tile_color, 20, 19);
        dot(box, 5, tile_color, 11, 23);
        break;
    case UI_MENU_CLEAN:     /* soap bubbles */
        ring(box, 20, WHITE, 2, 12);
        ring(box, 14, WHITE, 20, 2);
        ring(box, 10, WHITE, 23, 22);
        break;
    case UI_MENU_SLEEP:     /* moon (a disc with a tile-coloured bite); a full sun for "Wake" */
        s_moon = dot(box, 28, 0xFFF3B0, 4, 4);
        s_moon_cover = dot(box, 24, tile_color, 14, 0);
        break;
    case UI_MENU_GAME:      /* game pad */
        lv_obj_set_pos(blob(box, 34, 20, 10, INK), 1, 9);
        bar(box, 10, 3, tile_color, 5, 18);
        bar(box, 3, 10, tile_color, 9, 14);
        dot(box, 5, tile_color, 23, 14);
        dot(box, 5, tile_color, 27, 20);
        break;
    case UI_MENU_MEDICINE:  /* white cross on a round pill */
        dot(box, 32, WHITE, 2, 2);
        bar(box, 18, 6, tile_color, 9, 15);
        bar(box, 6, 18, tile_color, 15, 9);
        break;
    case UI_MENU_STATS:     /* bar chart */
        bar(box, 7, 12, INK, 5, 22);
        bar(box, 7, 20, INK, 15, 14);
        bar(box, 7, 30, INK, 25, 4);
        break;
    case UI_MENU_SETTINGS:  /* sliders */
        for (int i = 0; i < 3; i++) {
            bar(box, 30, 3, INK, 3, 6 + i * 11);
            dot(box, 9, WHITE, i == 1 ? 20 : (i == 0 ? 8 : 14), 3 + i * 11);
        }
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------ tile geometry + animation */

static void tile_apply(tile_t *t)
{
    const int32_t w = t->w * t->scale / FULL, h = t->h * t->scale / FULL;
    const int32_t lip = LIP * t->scale / FULL;
    lv_obj_set_pos(t->root, t->x + (t->w - w) / 2, t->y + (t->h - h) / 2);
    lv_obj_set_size(t->root, w, h);
    lv_obj_set_size(t->base, w, h);
    lv_obj_set_size(t->face, w, h - lip);
    lv_obj_set_y(t->face, t->pressed ? (lip < PRESS_DROP ? lip : PRESS_DROP) : 0);
    /* The icon and label keep their size: show them only once the tile is big enough to hold
     * them (pressing squishes to PRESS_SCALE, well above this). */
    const bool content = t->scale >= CONTENT_SCALE;
    lv_obj_set_hidden(t->icon, !content);
    lv_obj_set_hidden(t->label, !content);
}

static void anim_scale(void *var, int32_t v)
{
    tile_t *t = var;
    t->scale = v < 0 ? 0 : v;
    tile_apply(t);
}

static void tile_anim(tile_t *t, int32_t to, uint32_t ms, uint32_t delay, lv_anim_path_cb_t path,
                      lv_anim_completed_cb_t done)
{
    lv_anim_delete(t, anim_scale);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, t);
    lv_anim_set_exec_cb(&a, anim_scale);
    lv_anim_set_values(&a, t->scale, to);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_delay(&a, delay);
    lv_anim_set_path_cb(&a, path);
    if (done != NULL) {
        lv_anim_set_completed_cb(&a, done);
    }
    lv_anim_start(&a);
}

static void tile_set(tile_t *t, int32_t scale)
{
    lv_anim_delete(t, anim_scale);
    t->scale = scale;
    tile_apply(t);
}

/* Show page p: its tiles pop in one after another, the other page's tiles are hidden. */
static void show_page(int p, bool animate)
{
    s_page = p;
    for (int q = 0; q < PAGES; q++) {
        for (int i = 0; i < PER_PAGE; i++) {
            tile_t *t = &s_tile[q][i];
            t->pressed = false;
            lv_obj_set_hidden(t->root, q != p);
            if (q != p) {
                tile_set(t, 0);
            } else if (animate) {
                tile_set(t, 0);
                tile_anim(t, FULL, POP_MS, (uint32_t)i * POP_STAGGER, lv_anim_path_overshoot, NULL);
            } else {
                tile_set(t, FULL);
            }
        }
    }
    /* The page pill slides to its dot (a few pixels: cheap) */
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

static void closed_done(lv_anim_t *a)
{
    (void)a;
    if (!s_open) {
        lv_obj_set_hidden(s_panel, true);
    }
}

static void on_tile(lv_event_t *e)
{
    /* Closing: the tiles only shrink away. A spring-back here would replace the close animation
     * of that tile, and the last tile's one hides the panel: after a swipe-down that started on
     * it, LVGL sends PRESS_LOST on release and the menu stayed on screen, closed (2026-12-21). */
    if (!s_open) {
        return;
    }
    tile_t *t = lv_event_get_user_data(e);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        t->pressed = true;
        tile_anim(t, PRESS_SCALE, PRESS_MS, 0, lv_anim_path_ease_out, NULL);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        t->pressed = false;
        tile_anim(t, FULL, SPRING_MS, 0, lv_anim_path_overshoot, NULL);
    } else if (code == LV_EVENT_CLICKED) {
        ui_menu_close();
        if (s_cb != NULL) {
            s_cb(t->item);
        }
    }
}

/* Swipe left/right: other page. Swipe down: close. */
static void on_gesture(lv_event_t *e)
{
    (void)e;
    lv_indev_t *indev = lv_indev_active();
    if (indev == NULL || !s_open) {   /* no page switch while closing: it would stop the close */
        return;
    }
    const lv_dir_t dir = lv_indev_get_gesture_dir(indev);
    if (dir == LV_DIR_BOTTOM) {
        lv_indev_wait_release(indev);   /* no click on the tile the swipe started on */
        ui_menu_close();
        if (s_cb != NULL) {
            s_cb(UI_MENU_CLOSED);
        }
    } else if ((dir == LV_DIR_LEFT && s_page < PAGES - 1) || (dir == LV_DIR_RIGHT && s_page > 0)) {
        lv_indev_wait_release(indev);
        show_page(s_page + (dir == LV_DIR_LEFT ? 1 : -1), true);
    }
}

/* ------------------------------------------------------------------ create */

static void tile_create(tile_t *t, int slot, ui_menu_item_t item)
{
    const int32_t sw = lv_display_get_horizontal_resolution(lv_display_get_default());
    const uint32_t color = k_items[item].color;
    t->item = item;
    t->w = (sw - 2 * MARGIN - GAP) / 2;
    t->h = TILE_H;
    t->x = MARGIN + (slot % 2) * (t->w + GAP);
    t->y = TILE_TOP + (slot / 2) * (TILE_H + GAP);

    t->root = lv_obj_create(s_panel);
    lv_obj_remove_style_all(t->root);
    lv_obj_set_scrollable(t->root, false);
    for (int i = 0; i < 4; i++) {
        static const lv_event_code_t codes[] = { LV_EVENT_PRESSED, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST,
                                                 LV_EVENT_CLICKED };
        lv_obj_add_event_cb(t->root, on_tile, codes[i], t);
    }
    t->base = blob(t->root, t->w, t->h, 16, darker(color));
    t->face = blob(t->root, t->w, t->h - LIP, 16, color);

    lv_obj_t *icon = lv_obj_create(t->face);
    lv_obj_remove_style_all(icon);
    lv_obj_set_size(icon, ICON, ICON);
    lv_obj_set_clickable(icon, false);
    lv_obj_set_scrollable(icon, false);
    lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 8);
    icon_draw(icon, item, color);
    t->icon = icon;

    lv_obj_t *label = lv_label_create(t->face);
    t->label = label;
    lv_label_set_text(label, k_items[item].text);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(TILE_TEXT), 0);
    lv_obj_align(label, LV_ALIGN_BOTTOM_MID, 0, -6);
    if (item == UI_MENU_SLEEP) {
        s_sleep_label = label;
    }
    t->scale = FULL;
    tile_apply(t);
}

void ui_menu_create(ui_menu_cb_t cb)
{
    s_cb = cb;
    /* The top layer must never scroll (a vertical drag would scroll it instead of producing the
     * swipe-down gesture). */
    lv_obj_set_scrollable(lv_layer_top(), false);
    s_panel = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_panel);
    lv_obj_set_size(s_panel, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(s_panel, lv_color_hex(PANEL_BG), 0);
    lv_obj_set_style_bg_opa(s_panel, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(s_panel, false);
    lv_obj_add_event_cb(s_panel, on_gesture, LV_EVENT_GESTURE, NULL);
    lv_obj_set_gesture_bubble(s_panel, false);   /* gestures stop at the panel (else they're lost) */
    lv_obj_set_hidden(s_panel, true);

    for (int p = 0; p < PAGES; p++) {
        for (int i = 0; i < PER_PAGE; i++) {
            tile_create(&s_tile[p][i], i, k_layout[p][i]);
        }
    }

    /* Page dots, and a pill that slides to the current one */
    lv_obj_t *dots = lv_obj_create(s_panel);
    lv_obj_remove_style_all(dots);
    lv_obj_set_size(dots, 8 + 14 * (PAGES - 1) + 10, 8);
    lv_obj_align(dots, LV_ALIGN_BOTTOM_MID, 0, -12);
    lv_obj_set_clickable(dots, false);
    lv_obj_set_scrollable(dots, false);
    for (int i = 0; i < PAGES; i++) {
        dot(dots, 8, DOT_OFF, 5 + i * 14, 0);
    }
    s_pill = blob(dots, 18, 8, 4, DOT_ON);

    show_page(0, false);
}

/* ------------------------------------------------------------------ public */

void ui_menu_set_page(int page)
{
    if (s_panel != NULL && page >= 0 && page < PAGES) {
        show_page(page, false);
    }
}

void ui_menu_open(bool pet_asleep)
{
    if (s_panel == NULL) {
        return;
    }
    lv_label_set_text(s_sleep_label, pet_asleep ? "Wake" : "Sleep");
    lv_obj_set_hidden(s_moon_cover, pet_asleep);            /* "Wake": a full sun */
    lv_obj_set_style_bg_color(s_moon, lv_color_hex(pet_asleep ? 0xFFD166 : 0xFFF3B0), 0);
    if (s_open) {
        return;
    }
    s_open = true;
    lv_obj_set_hidden(s_panel, false);
    lv_obj_move_foreground(s_panel);
    show_page(0, true);   /* always the everyday page first (owner) */
}

void ui_menu_close(void)
{
    if (s_panel == NULL || !s_open) {
        return;
    }
    s_open = false;
    for (int i = 0; i < PER_PAGE; i++) {
        tile_t *t = &s_tile[s_page][i];
        t->pressed = false;
        tile_anim(t, 0, CLOSE_MS, (uint32_t)i * CLOSE_STAGGER, lv_anim_path_ease_in,
                  i == PER_PAGE - 1 ? closed_done : NULL);
    }
}

bool ui_menu_is_open(void)
{
    return s_open;
}
