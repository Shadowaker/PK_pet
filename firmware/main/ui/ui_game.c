#include "ui_game.h"
#include "personality.h"
#include "lvgl.h"

#include <stdio.h>

#define BG          0x15171F
#define TEXT        0xF2F2F7
#define COOKIE      0xE3A857
#define CHIP        0x6B3E1F
#define STINKY      0x8E5BD6
#define STINK_LINE  0x8BE08B
#define HEART_ON    0xFF4D6D
#define HEART_OFF   0x3A3D52

static lv_obj_t *s_root, *s_player, *s_pupil[2], *s_score, *s_time, *s_big, *s_small;
static lv_obj_t *s_heart[SG_LIVES];
static lv_obj_t *s_item[SG_MAX_ITEMS][2];   /* [0] = cookie, [1] = stinky */
static ui_game_done_cb_t s_on_done;
static float s_last_x;

static lv_obj_t *blob(lv_obj_t *parent, int w, int h, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_clickable(o, false);
    lv_obj_set_scrollable(o, false);
    return o;
}

static lv_obj_t *text(lv_obj_t *parent, const lv_font_t *font)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(TEXT), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, "");
    return l;
}

static void on_tap(lv_event_t *e)
{
    (void)e;
    if (s_on_done != NULL && !lv_obj_is_hidden(s_small) && lv_obj_get_user_data(s_small) != NULL) {
        s_on_done();
    }
}

void ui_game_create(ui_game_done_cb_t on_done)
{
    s_on_done = on_done;
    s_root = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, SG_W, SG_H);
    lv_obj_set_style_bg_color(s_root, lv_color_hex(BG), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(s_root, false);
    lv_obj_add_event_cb(s_root, on_tap, LV_EVENT_CLICKED, NULL);
    lv_obj_set_hidden(s_root, true);

    /* ground line */
    lv_obj_t *ground = blob(s_root, SG_W, 3, 0x2C3044);
    lv_obj_set_style_radius(ground, 0, 0);
    lv_obj_set_pos(ground, 0, SG_PLAYER_Y + 32);

    /* items: a cookie and a stinky blob per slot, shown as needed */
    for (int i = 0; i < SG_MAX_ITEMS; i++) {
        lv_obj_t *c = blob(s_root, SG_ITEM_D, SG_ITEM_D, COOKIE);
        static const int chips[3][2] = { { 4, 5 }, { 11, 9 }, { 6, 13 } };
        for (int k = 0; k < 3; k++) {
            lv_obj_t *chip = blob(c, 4, 4, CHIP);
            lv_obj_set_pos(chip, chips[k][0], chips[k][1]);
        }
        lv_obj_t *st = blob(s_root, SG_ITEM_D, SG_ITEM_D, STINKY);
        lv_obj_set_style_border_color(st, lv_color_hex(STINK_LINE), 0);
        lv_obj_set_style_border_width(st, 2, 0);
        lv_obj_t *eye = blob(st, 5, 5, 0x2B2D42);
        lv_obj_set_pos(eye, 5, 6);
        eye = blob(st, 5, 5, 0x2B2D42);
        lv_obj_set_pos(eye, 10, 6);
        s_item[i][0] = c;
        s_item[i][1] = st;
        lv_obj_set_hidden(c, true);
        lv_obj_set_hidden(st, true);
    }

    /* player: mini Mochi */
    s_player = blob(s_root, SG_PLAYER_W, 32, PET_COLOR_BODY);
    lv_obj_set_style_border_color(s_player, lv_color_hex(PET_COLOR_BODY_DARK), 0);
    lv_obj_set_style_border_width(s_player, 2, 0);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *w = blob(s_player, 10, 12, PET_COLOR_EYE_WHITE);
        lv_obj_set_pos(w, 9 + i * 15, 6);
        s_pupil[i] = blob(w, 6, 6, PET_COLOR_PUPIL);
        lv_obj_align(s_pupil[i], LV_ALIGN_CENTER, 0, 1);
    }

    /* HUD */
    s_score = text(s_root, &lv_font_montserrat_20);
    lv_obj_set_pos(s_score, 8, 6);
    s_time = text(s_root, &lv_font_montserrat_14);
    lv_obj_set_pos(s_time, 10, 30);
    for (int i = 0; i < SG_LIVES; i++) {
        /* heart = two dots and a turned square, small */
        lv_obj_t *h = lv_obj_create(s_root);
        lv_obj_remove_style_all(h);
        lv_obj_set_size(h, 16, 15);
        lv_obj_set_pos(h, SG_W - 24 - i * 20, 10);
        lv_obj_set_clickable(h, false);
        for (int k = 0; k < 2; k++) {
            lv_obj_t *d = blob(h, 9, 9, HEART_ON);
            lv_obj_set_pos(d, k * 7, 0);
        }
        lv_obj_t *sq = blob(h, 9, 9, HEART_ON);
        lv_obj_set_style_radius(sq, 1, 0);
        lv_obj_set_pos(sq, 3, 3);
        lv_obj_set_style_transform_pivot_x(sq, 4, 0);
        lv_obj_set_style_transform_pivot_y(sq, 4, 0);
        lv_obj_set_style_transform_rotation(sq, 450, 0);
        s_heart[i] = h;
    }
    s_big = text(s_root, &lv_font_montserrat_28);
    lv_obj_align(s_big, LV_ALIGN_CENTER, 0, -20);
    s_small = text(s_root, &lv_font_montserrat_14);
    lv_obj_set_width(s_small, SG_W - 20);
    lv_label_set_long_mode(s_small, LV_LABEL_LONG_WRAP);
    lv_obj_align(s_small, LV_ALIGN_CENTER, 0, 26);
}

void ui_game_show(bool show)
{
    if (s_root == NULL) {
        return;
    }
    lv_obj_set_hidden(s_root, !show);
    if (show) {
        lv_obj_move_foreground(s_root);
        lv_obj_set_user_data(s_small, NULL);
    }
}

bool ui_game_is_shown(void)
{
    return s_root != NULL && !lv_obj_is_hidden(s_root);
}

static void set_heart(lv_obj_t *h, bool on)
{
    const lv_color_t c = lv_color_hex(on ? HEART_ON : HEART_OFF);
    for (uint32_t i = 0; i < lv_obj_get_child_count(h); i++) {
        lv_obj_t *part = lv_obj_get_child(h, (int32_t)i);
        if (!lv_color_eq(lv_obj_get_style_bg_color(part, 0), c)) {
            lv_obj_set_style_bg_color(part, c, 0);
        }
    }
}

void ui_game_render(const snack_game_t *g)
{
    if (s_root == NULL) {
        return;
    }
    char buf[48];
    snprintf(buf, sizeof(buf), "%d", g->score);
    lv_label_set_text(s_score, buf);
    snprintf(buf, sizeof(buf), "%d s", snack_game_seconds_left(g));
    lv_label_set_text(s_time, buf);
    for (int i = 0; i < SG_LIVES; i++) {
        set_heart(s_heart[i], i < g->lives);
    }

    const int px = (int)g->player_x;
    if (lv_obj_get_x(s_player) != px || lv_obj_get_y(s_player) != SG_PLAYER_Y) {
        lv_obj_set_pos(s_player, px, SG_PLAYER_Y);
    }
    /* eyes look the way Mochi slides */
    const int look = g->player_x < s_last_x - 0.5f ? -2 : (g->player_x > s_last_x + 0.5f ? 2 : 0);
    s_last_x = g->player_x;
    for (int i = 0; i < 2; i++) {
        lv_obj_align(s_pupil[i], LV_ALIGN_CENTER, look, 1);
    }

    for (int i = 0; i < SG_MAX_ITEMS; i++) {
        const sg_item_t *it = &g->items[i];
        for (int k = 0; k < 2; k++) {
            const bool show = g->phase == SG_PLAYING && it->kind == (k == 0 ? SG_ITEM_COOKIE : SG_ITEM_STINKY);
            if (lv_obj_is_hidden(s_item[i][k]) == show) {
                lv_obj_set_hidden(s_item[i][k], !show);
            }
            if (show) {
                lv_obj_set_pos(s_item[i][k], (int32_t)it->x, (int32_t)it->y);
            }
        }
    }

    if (g->phase == SG_COUNTDOWN) {
        snprintf(buf, sizeof(buf), "%d", snack_game_countdown(g));
        lv_label_set_text(s_big, buf);
        lv_label_set_text(s_small, "Tilt to move Mochi!\nCatch cookies, dodge the stinky ones");
        lv_obj_set_hidden(s_big, false);
        lv_obj_set_hidden(s_small, false);
    } else if (g->phase == SG_PLAYING) {
        const bool go = g->t_ms < 600;
        lv_label_set_text(s_big, "Go!");
        lv_obj_set_hidden(s_big, !go);
        lv_obj_set_hidden(s_small, true);
    } else {
        snprintf(buf, sizeof(buf), "Score %d", g->score);
        lv_label_set_text(s_big, buf);
        lv_label_set_text(s_small, g->score >= 15 ? "Amazing! Mochi is thrilled!\n\ntap to finish"
                                  : g->score >= 6 ? "Yum! That was fun!\n\ntap to finish"
                                                  : "Mochi had fun anyway!\n\ntap to finish");
        lv_obj_set_user_data(s_small, (void *)1); /* tapping now finishes */
        lv_obj_set_hidden(s_big, false);
        lv_obj_set_hidden(s_small, false);
    }
}
