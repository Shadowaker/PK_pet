#include "ui_face.h"
#include "personality.h"

#include <math.h>
#include <stdbool.h>
#include <stdlib.h>

/* ------------------------------------------------------------------ geometry (240x240 screen)
 * Offsets are from the centre of the body. */
#define BODY_W        216
#define BODY_H        200
#define BODY_Y        8
#define EYE_W         62
#define EYE_H         74
#define EYE_DX        45
#define EYE_Y         (-22)
#define PUPIL_D       30
#define GLINT_D       9
#define EYE_RIM       2                /* body-coloured rim: hides the eye's anti-aliased edge under the lid */
#define LID_W         (EYE_W * 2)      /* wider than the eye so a tilted lid still covers it */
#define SHUT_D        40               /* closed-eye arc */
#define SHUT_FROM     0.85f            /* lid amount at which the closed-eye stroke appears */
#define MOUTH_Y       40               /* mouth line, from body centre */
#define MOUTH_W       44               /* closed-mouth width */
#define MOUTH_STROKE  5
#define CHEEK_W       34
#define CHEEK_H       18
#define CHEEK_DX      76
#define CHEEK_Y       26
#define HEART_W       30
#define HEART_H       28

/* ------------------------------------------------------------------ animation tuning */
#define FRAME_MS          33           /* ~30 fps */
#define FRAME_SLOW_MS     66           /* ~15 fps while the screen is dimmed */
#define BLEND_MS          300          /* expression change */
#define BLINK_GAP_MIN_MS  2000
#define BLINK_GAP_MAX_MS  6000
#define BLINK_CLOSE_MS    70
#define BLINK_HOLD_MS     40
#define BLINK_OPEN_MS     70
#define BLINK_DOUBLE_PCT  20
#define BLINK_DOUBLE_GAP  120
#define LOOK_GAP_MIN_MS   1500
#define LOOK_GAP_MAX_MS   4000
#define LOOK_CENTER_PCT   30
#define LOOK_MAX_X        10
#define LOOK_MAX_Y        14
#define LOOK_EASE         0.18f
#define FOLLOW_GAIN       0.12f        /* pupil px per px of finger distance from the eye */
#define FOLLOW_EASE       0.35f        /* faster than idle glances: feels attached to the finger */
#define BREATH_PERIOD_MS  4000
#define BREATH_AMP_PX     3
#define SPIRAL_DEG_PER_S  360
#define ZZZ_PERIOD_MS     2400
#define EGG_W             124
#define EGG_H             156
#define EGG_Y             (-6)              /* from screen centre */
#define EGG_WOBBLE_MS     420               /* one side-to-side wiggle */
#define EGG_WOBBLE_PX     5
#define EGG_GAP_MAX_MS    4000              /* time between wiggles, early egg */
#define EGG_GAP_MIN_MS    900               /* ... about to hatch */
#define EGG_SHELL         0xFFF1D0
#define EGG_SHELL_EDGE    0xE3C98F
#define EGG_CRACK         0x8A6A3A

/* ------------------------------------------------------------------ expressions */
enum {
    EX_HEARTS  = 1 << 0,   /* heart pupils */
    EX_SPIRALS = 1 << 1,   /* spinning spiral eyes */
    EX_ZZZ     = 1 << 2,   /* floating Z z z */
    EX_SWEAT   = 1 << 3,   /* sweat drop by the right eye */
    EX_TEAR    = 1 << 4,   /* tear under the left eye */
    EX_DROOL   = 1 << 5,   /* drool at the mouth corner */
    EX_TALK    = 1 << 6,   /* mouth opening animated */
    EX_EGG     = 1 << 7,   /* no face: the egg */
};
enum {
    IDLE_BLINK = 1 << 0,
    IDLE_LOOK  = 1 << 1,
};

typedef struct {
    float lid;       /* top lid closure 0 open .. 1 closed */
    float brow;      /* lid tilt, degrees: + inner corners down (angry), - outer down (sad) */
    float eye_h;     /* eye height scale */
    float pupil;     /* pupil size scale */
    float gaze_y;    /* pupil vertical bias, px (+ down) */
    float curve;     /* mouth: -1 frown .. +1 smile */
    float open;      /* mouth opening 0 .. 1 */
    float cheek;     /* blush 0 .. 1 */
    uint32_t body;   /* body colour 0xRRGGBB */
    uint8_t extras;  /* EX_* */
    uint8_t idle;    /* IDLE_* */
} expr_params_t;

#define B PET_COLOR_BODY
static const expr_params_t k_expr[UI_EXPR_COUNT] = {
    /*                     lid   brow  eye_h pupil gaze  curve  open  cheek body       extras              idle */
    [UI_EXPR_NEUTRAL]   = { 0.00f,  0, 1.00f, 1.00f,  0, 0.60f, 0.00f, 0.8f, B,        0,                  IDLE_BLINK | IDLE_LOOK },
    [UI_EXPR_HAPPY]     = { 0.00f,  0, 1.00f, 1.05f,  0, 1.00f, 0.45f, 1.0f, B,        0,                  IDLE_BLINK | IDLE_LOOK },
    [UI_EXPR_SAD]       = { 0.25f,-16, 1.00f, 1.00f,  5,-0.70f, 0.00f, 0.0f, B,        EX_TEAR,            IDLE_BLINK },
    [UI_EXPR_HUNGRY]    = { 0.10f, -6, 1.00f, 1.00f,  7, 0.20f, 0.55f, 0.6f, B,        EX_DROOL,           IDLE_BLINK | IDLE_LOOK },
    [UI_EXPR_SLEEPY]    = { 0.55f,  0, 1.00f, 0.95f,  4, 0.20f, 0.00f, 0.6f, B,        0,                  IDLE_BLINK },
    [UI_EXPR_ASLEEP]    = { 1.00f,  0, 1.00f, 1.00f,  0, 0.30f, 0.12f, 0.6f, B,        EX_ZZZ,             0 },
    [UI_EXPR_ANGRY]     = { 0.30f, 22, 1.00f, 0.90f,  0,-0.60f, 0.00f, 0.0f, 0xF2A08E, 0,                  IDLE_BLINK },
    [UI_EXPR_DIZZY]     = { 0.00f,  0, 1.00f, 1.00f,  0,-0.20f, 0.30f, 0.0f, B,        EX_SPIRALS,         0 },
    [UI_EXPR_SURPRISED] = { 0.00f,  0, 1.15f, 0.65f,  0, 0.00f, 0.75f, 0.6f, B,        0,                  IDLE_BLINK },
    [UI_EXPR_LOVE]      = { 0.00f,  0, 1.00f, 1.00f,  0, 1.00f, 0.20f, 1.0f, B,        EX_HEARTS,          IDLE_BLINK },
    [UI_EXPR_SICK]      = { 0.35f, -8, 1.00f, 0.90f,  3,-0.35f, 0.00f, 0.0f, 0xB4CC9C, EX_SWEAT,           IDLE_BLINK },
    [UI_EXPR_TALKING]   = { 0.00f,  0, 1.00f, 1.00f,  0, 0.50f, 0.30f, 0.8f, B,        EX_TALK,            IDLE_BLINK | IDLE_LOOK },
    [UI_EXPR_LISTENING] = { 0.00f,  0, 1.08f, 1.05f, -6, 0.30f, 0.15f, 0.8f, B,        0,                  IDLE_BLINK },
    [UI_EXPR_EGG]       = { 1.00f,  0, 1.00f, 1.00f,  0, 0.30f, 0.00f, 0.0f, B,        EX_EGG,             0 },
};
#undef B

static const char *const k_expr_name[UI_EXPR_COUNT] = {
    "NEUTRAL", "HAPPY", "SAD", "HUNGRY", "SLEEPY", "ASLEEP", "ANGRY",
    "DIZZY", "SURPRISED", "LOVE", "SICK", "TALKING", "LISTENING", "EGG",
};

/* ------------------------------------------------------------------ objects and state */
typedef struct {
    lv_obj_t *white;   /* eye white; clips pupil, lid and spiral to its oval */
    lv_obj_t *pupil;
    lv_obj_t *glint;
    lv_obj_t *lid;     /* body-coloured, slides down / tilts */
    lv_obj_t *shut;    /* closed-eye stroke */
    lv_obj_t *heart;
    lv_obj_t *spiral[3];
} eye_t;

static struct {
    lv_obj_t *screen;
    lv_obj_t *body;
    eye_t eye[2];
    lv_obj_t *cheek[2];
    lv_obj_t *mouth_line;   /* arc: closed mouth */
    lv_obj_t *mouth_open;   /* clipping box for the open mouth */
    lv_obj_t *mouth_shape;  /* dark oval inside it; taller than the box when smiling -> D shape */
    lv_obj_t *tongue;
    lv_obj_t *sweat, *tear, *drool;
    lv_obj_t *zzz[3];
    lv_obj_t *egg, *egg_shadow, *crack[2];
    float egg_progress;
    uint32_t egg_wobble_start, egg_next_wobble;

    ui_expr_t expr;
    expr_params_t from, to, cur;
    uint32_t blend_start_ms;
    uint32_t blend_ms;
    bool blending;

    uint32_t rng;
    uint32_t next_blink_ms, blink_start_ms;
    bool blinking;
    float look_x[2], look_y[2], target_x[2], target_y[2];   /* per eye */
    bool finger_down;
    lv_point_t finger;                                      /* screen coordinates */
    uint32_t next_look_ms;
} s_face = { .rng = 0x6D6F6368u /* "moch" */ };

/* ------------------------------------------------------------------ helpers */

static void ui_face_tick(lv_timer_t *timer);
static lv_timer_t *s_frame_timer;

/* --- care hints (poops, need tags) */
#define POOP_COLOR      0x8B5A2B
#define POOP_DARK       0x6B4423
#define MAX_POOPS       3
#define MAX_NEED_TAGS   3
static lv_obj_t *s_poop[MAX_POOPS];
static lv_obj_t *s_need_tag[MAX_NEED_TAGS];
/* Bottom corners, outside the round body (checked in ui_sim) */
static const lv_point_t k_poop_pos[MAX_POOPS] = { { 6, 210 }, { 208, 210 }, { 36, 216 } };
static const struct {
    unsigned flag;
    const char *text;
    uint32_t color;                    /* the matching menu colour */
} k_needs[] = {
    { UI_NEED_SICK,   "Sick",   0xFF6B6B },
    { UI_NEED_HUNGRY, "Hungry", 0xFFA94D },
    { UI_NEED_TIRED,  "Tired",  0xA78BFA },
    { UI_NEED_DIRTY,  "Dirty",  0x5CC8FF },
    { UI_NEED_BORED,  "Bored",  0xFF6B9A },
};
static void on_touch(lv_event_t *e);

void ui_face_seed(uint32_t seed)
{
    s_face.rng = seed != 0 ? seed : 1;
}

static uint32_t rnd(void) /* xorshift32 */
{
    uint32_t x = s_face.rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_face.rng = x;
    return x;
}

static int32_t rnd_range(int32_t lo, int32_t hi)
{
    return lo + (int32_t)(rnd() % (uint32_t)(hi - lo + 1));
}

static float lerpf(float a, float b, float t)
{
    return a + (b - a) * t;
}

static uint32_t lerp_rgb(uint32_t a, uint32_t b, float t)
{
    uint32_t out = 0;
    for (int sh = 0; sh <= 16; sh += 8) {
        const float ca = (float)((a >> sh) & 0xFF), cb = (float)((b >> sh) & 0xFF);
        out |= (uint32_t)lroundf(lerpf(ca, cb, t)) << sh;
    }
    return out;
}

static float ease_in_out(float t)
{
    return t < 0.5f ? 2.0f * t * t : 1.0f - 2.0f * (1.0f - t) * (1.0f - t);
}

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* A plain shape: no style except a filled colour and round corners. */
static lv_obj_t *shape(lv_obj_t *parent, int w, int h, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    return o;
}

static lv_obj_t *stroke_arc(lv_obj_t *parent, int d, uint32_t color, int width)
{
    lv_obj_t *a = lv_arc_create(parent);
    lv_obj_remove_style_all(a);
    lv_obj_set_size(a, d, d);
    lv_arc_set_bg_angles(a, 0, 0);
    lv_obj_set_style_arc_color(a, lv_color_hex(color), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(a, width, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(a, true, LV_PART_INDICATOR);
    lv_obj_set_clickable(a, false);
    return a;
}

/* Heart: two circles plus a square turned 45 degrees. */
static lv_obj_t *heart_create(lv_obj_t *parent)
{
    lv_obj_t *h = lv_obj_create(parent);
    lv_obj_remove_style_all(h);
    lv_obj_set_size(h, HEART_W, HEART_H);
    lv_obj_set_scrollable(h, false);
    lv_obj_set_clickable(h, false);
    const uint32_t red = 0xFF4D6D;
    lv_obj_t *l = shape(h, 16, 16, red);
    lv_obj_set_pos(l, 0, 0);
    lv_obj_t *r = shape(h, 16, 16, red);
    lv_obj_set_pos(r, 14, 0);
    lv_obj_t *sq = shape(h, 16, 16, red);
    lv_obj_set_style_radius(sq, 2, 0);
    lv_obj_set_pos(sq, 7, 5);
    lv_obj_set_style_transform_pivot_x(sq, 8, 0);
    lv_obj_set_style_transform_pivot_y(sq, 8, 0);
    lv_obj_set_style_transform_rotation(sq, 450, 0);
    return h;
}

/* Drop (sweat / tear / drool): an oval, pointy top suggested by a smaller oval above it. */
static lv_obj_t *drop_create(lv_obj_t *parent, int w, int h)
{
    lv_obj_t *d = shape(parent, w, h, 0x8FD3FF);
    lv_obj_set_style_border_color(d, lv_color_hex(0x5AAEE0), 0);
    lv_obj_set_style_border_width(d, 2, 0);
    lv_obj_set_hidden(d, true);
    return d;
}

/* ------------------------------------------------------------------ construction */

static void eye_create(eye_t *e, lv_obj_t *body, int dx)
{
    e->white = shape(body, EYE_W, EYE_H, PET_COLOR_EYE_WHITE);
    lv_obj_set_style_clip_corner(e->white, true, 0);
    lv_obj_set_style_border_color(e->white, lv_color_hex(PET_COLOR_BODY), 0);
    lv_obj_set_style_border_width(e->white, EYE_RIM, 0);
    lv_obj_align(e->white, LV_ALIGN_CENTER, dx, EYE_Y);

    e->pupil = shape(e->white, PUPIL_D, PUPIL_D, PET_COLOR_PUPIL);
    lv_obj_align(e->pupil, LV_ALIGN_CENTER, 0, 4);
    e->glint = shape(e->pupil, GLINT_D, GLINT_D, PET_COLOR_EYE_WHITE);
    lv_obj_align(e->glint, LV_ALIGN_TOP_RIGHT, -5, 5);

    e->heart = heart_create(e->white);
    lv_obj_align(e->heart, LV_ALIGN_CENTER, 0, 2);
    lv_obj_set_hidden(e->heart, true);

    static const int sd[3] = { 34, 22, 10 };
    for (int i = 0; i < 3; i++) {
        e->spiral[i] = stroke_arc(e->white, sd[i], PET_COLOR_PUPIL, 4);
        lv_arc_set_angles(e->spiral[i], 0, 270);
        lv_obj_align(e->spiral[i], LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_hidden(e->spiral[i], true);
    }

    /* Lid: inside the eye (clipped to its oval, so a tilted lid's top and side edges never show),
     * body-coloured, slides down and tilts about its bottom centre. */
    e->lid = shape(e->white, LID_W, EYE_H, PET_COLOR_BODY);
    lv_obj_set_style_radius(e->lid, 0, 0);
    lv_obj_set_hidden(e->lid, true);

    e->shut = stroke_arc(body, SHUT_D, PET_COLOR_PUPIL, 5);
    lv_arc_set_angles(e->shut, 35, 145);
    lv_obj_align(e->shut, LV_ALIGN_CENTER, dx, EYE_Y + EYE_H / 2 - SHUT_D + 6);
    lv_obj_set_hidden(e->shut, true);
}

/* Zig-zag crack lines across the shell (points relative to the egg). */
static const lv_point_precise_t k_crack1[] = { { 22, 78 }, { 38, 68 }, { 50, 82 }, { 64, 70 }, { 76, 84 }, { 90, 72 } };
static const lv_point_precise_t k_crack2[] = { { 62, 70 }, { 70, 56 }, { 82, 62 }, { 92, 48 }, { 104, 58 }, { 112, 74 } };

/* Egg curve, v = -1 (top) .. 1 (bottom): half-width = sqrt(1 - v^2) * (1 + EGG_SKEW * v),
 * normalised so the widest point is 1. Wider below the middle, narrower on top. */
#define EGG_SKEW  0.22f
#define EGG_RIM   4.0f      /* outline width, px */
#define EGG_SS    4         /* supersampling per axis */

static float egg_halfwidth(float v)
{
    if (v <= -1.0f || v >= 1.0f) {
        return 0.0f;
    }
    /* widest at v = (sqrt(1 + 8 k^2) - 1) / (4 k) for this curve; precomputed peak for EGG_SKEW */
    static float peak;
    if (peak == 0.0f) {
        for (float t = -1.0f; t <= 1.0f; t += 0.001f) {
            const float w = sqrtf(1.0f - t * t) * (1.0f + EGG_SKEW * t);
            if (w > peak) {
                peak = w;
            }
        }
    }
    return sqrtf(1.0f - v * v) * (1.0f + EGG_SKEW * v) / peak;
}

static void egg_render(lv_obj_t *canvas)
{
    const int w = EGG_W + 8, h = EGG_H + 8;
    /* Large block: on the board this lands in PSRAM (SPIRAM_USE_MALLOC). Kept for the app's life. */
    lv_color32_t *buf = malloc((size_t)w * h * sizeof(lv_color32_t));
    /* Half-widths per sub-row (outer shell and inner edge of the rim): the curve only depends on y. */
    float *half = malloc((size_t)h * EGG_SS * 2 * sizeof(float));
    if (buf == NULL || half == NULL) {
        free(buf);
        free(half);
        return;
    }
    const float cx = w / 2.0f, cy = h / 2.0f;
    const float hw = EGG_W / 2.0f, hh = EGG_H / 2.0f;
    for (int r = 0; r < h * EGG_SS; r++) {
        const float y = (r + 0.5f) / EGG_SS;
        half[r * 2] = egg_halfwidth((y - cy) / hh) * hw;
        half[r * 2 + 1] = egg_halfwidth((y - cy) / (hh - EGG_RIM)) * (hw - EGG_RIM);
    }
    const lv_color32_t shell = lv_color32_make((EGG_SHELL >> 16) & 0xFF, (EGG_SHELL >> 8) & 0xFF, EGG_SHELL & 0xFF, 255);
    const lv_color32_t edge = lv_color32_make((EGG_SHELL_EDGE >> 16) & 0xFF, (EGG_SHELL_EDGE >> 8) & 0xFF,
                                              EGG_SHELL_EDGE & 0xFF, 255);
    for (int py = 0; py < h; py++) {
        for (int px = 0; px < w; px++) {
            int outer = 0, inner = 0;
            for (int sy = 0; sy < EGG_SS; sy++) {
                const float *hr = &half[(py * EGG_SS + sy) * 2];
                for (int sx = 0; sx < EGG_SS; sx++) {
                    const float dx = fabsf(px + (sx + 0.5f) / EGG_SS - cx);
                    if (dx <= hr[0]) {
                        outer++;
                        inner += dx <= hr[1];
                    }
                }
            }
            lv_color32_t c = { 0 };
            if (outer > 0) {
                const float t = (float)inner / outer;   /* 1 = shell, 0 = rim */
                c.red = (uint8_t)lroundf(edge.red + (shell.red - edge.red) * t);
                c.green = (uint8_t)lroundf(edge.green + (shell.green - edge.green) * t);
                c.blue = (uint8_t)lroundf(edge.blue + (shell.blue - edge.blue) * t);
                c.alpha = (uint8_t)(outer * 255 / (EGG_SS * EGG_SS));
            }
            buf[py * w + px] = c;
        }
    }
    free(half);
    lv_canvas_set_buffer(canvas, buf, w, h, LV_COLOR_FORMAT_ARGB8888);
}

static void egg_create(lv_obj_t *parent)
{
    s_face.egg_shadow = shape(parent, EGG_W - 24, 16, 0x08090C);
    lv_obj_align(s_face.egg_shadow, LV_ALIGN_CENTER, 0, EGG_Y + EGG_H / 2 + 4);
    lv_obj_set_hidden(s_face.egg_shadow, true);

    /* Container (no background) holding the egg: moving it wobbles everything together. */
    s_face.egg = lv_obj_create(parent);
    lv_obj_remove_style_all(s_face.egg);
    lv_obj_set_size(s_face.egg, EGG_W + 8, EGG_H + 8);
    lv_obj_set_scrollable(s_face.egg, false);
    lv_obj_set_clickable(s_face.egg, false);
    lv_obj_align(s_face.egg, LV_ALIGN_CENTER, 0, EGG_Y);
    lv_obj_set_hidden(s_face.egg, true);

    /* Shell: a real egg curve rendered once into a canvas (LVGL radii only make stadiums). */
    lv_obj_t *canvas = lv_canvas_create(s_face.egg);
    egg_render(canvas);
    lv_obj_set_pos(canvas, 0, 0);

    /* Mint spots: Mochi's colour showing through */
    static const struct { int x, y, d; } spots[] = { { 40, 38, 20 }, { 80, 100, 30 }, { 30, 116, 14 } };
    for (size_t i = 0; i < sizeof(spots) / sizeof(spots[0]); i++) {
        lv_obj_t *sp = shape(s_face.egg, spots[i].d, spots[i].d, PET_COLOR_BODY);
        lv_obj_set_pos(sp, spots[i].x, spots[i].y);
    }

    const lv_point_precise_t *pts[2] = { k_crack1, k_crack2 };
    for (int i = 0; i < 2; i++) {
        s_face.crack[i] = lv_line_create(s_face.egg);
        lv_line_set_points(s_face.crack[i], pts[i], 6);
        lv_obj_set_style_line_color(s_face.crack[i], lv_color_hex(EGG_CRACK), 0);
        lv_obj_set_style_line_width(s_face.crack[i], 3, 0);
        lv_obj_set_style_line_rounded(s_face.crack[i], true, 0);
        lv_obj_set_hidden(s_face.crack[i], true);
    }
}

void ui_face_set_egg_progress(float progress)
{
    s_face.egg_progress = progress < 0.0f ? 0.0f : (progress > 1.0f ? 1.0f : progress);
}

/* A poop: three stacked brown blobs, 26 x 22 px */
static lv_obj_t *poop_create(lv_obj_t *parent, int x, int y)
{
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_remove_style_all(c);
    lv_obj_set_size(c, 26, 22);
    lv_obj_set_pos(c, x, y);
    lv_obj_set_clickable(c, false);
    static const struct { int w, h, x, y; } blob[] = { { 26, 10, 0, 12 }, { 18, 9, 4, 6 }, { 10, 8, 8, 0 } };
    for (int i = 0; i < 3; i++) {
        lv_obj_t *b = lv_obj_create(c);
        lv_obj_remove_style_all(b);
        lv_obj_set_size(b, blob[i].w, blob[i].h);
        lv_obj_set_pos(b, blob[i].x, blob[i].y);
        lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(i == 0 ? POOP_DARK : POOP_COLOR), 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_clickable(b, false);
    }
    lv_obj_set_hidden(c, true);
    return c;
}

static void care_create(lv_obj_t *parent)
{
    for (int i = 0; i < MAX_POOPS; i++) {
        s_poop[i] = poop_create(parent, k_poop_pos[i].x, k_poop_pos[i].y);
    }
    for (int i = 0; i < MAX_NEED_TAGS; i++) {
        lv_obj_t *l = lv_label_create(parent);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(PET_COLOR_BACKGROUND), 0);
        lv_obj_set_style_bg_opa(l, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(l, 8, 0);
        lv_obj_set_style_pad_hor(l, 6, 0);
        lv_obj_set_style_pad_ver(l, 1, 0);
        lv_obj_set_pos(l, 4, 4 + i * 22);
        lv_obj_set_clickable(l, false);
        lv_obj_set_hidden(l, true);
        s_need_tag[i] = l;
    }
}

void ui_face_create(lv_obj_t *parent)
{
    s_face.screen = parent;
    lv_obj_set_style_bg_color(parent, lv_color_hex(PET_COLOR_BACKGROUND), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(parent, false);

    s_face.body = shape(parent, BODY_W, BODY_H, PET_COLOR_BODY);
    lv_obj_set_style_border_color(s_face.body, lv_color_hex(PET_COLOR_BODY_DARK), 0);
    lv_obj_set_style_border_width(s_face.body, 4, 0);
    lv_obj_align(s_face.body, LV_ALIGN_CENTER, 0, BODY_Y);

    for (int i = 0; i < 2; i++) {
        const int side = i == 0 ? -1 : 1;
        s_face.cheek[i] = shape(s_face.body, CHEEK_W, CHEEK_H, PET_COLOR_CHEEK);
        lv_obj_align(s_face.cheek[i], LV_ALIGN_CENTER, side * CHEEK_DX, CHEEK_Y);
        eye_create(&s_face.eye[i], s_face.body, side * EYE_DX);
    }

    s_face.mouth_line = stroke_arc(s_face.body, MOUTH_W, PET_COLOR_MOUTH, MOUTH_STROKE);
    s_face.mouth_open = lv_obj_create(s_face.body);  /* plain box: clips its child to a rectangle */
    lv_obj_remove_style_all(s_face.mouth_open);
    lv_obj_set_scrollable(s_face.mouth_open, false);
    lv_obj_set_clickable(s_face.mouth_open, false);
    s_face.mouth_shape = shape(s_face.mouth_open, 30, 20, PET_COLOR_MOUTH);
    lv_obj_set_style_clip_corner(s_face.mouth_shape, true, 0);
    s_face.tongue = shape(s_face.mouth_shape, 24, 16, 0xFF7A8A);
    lv_obj_set_hidden(s_face.mouth_open, true);

    s_face.sweat = drop_create(s_face.body, 12, 18);
    lv_obj_align(s_face.sweat, LV_ALIGN_CENTER, EYE_DX + 36, EYE_Y - 30);
    s_face.tear = drop_create(s_face.body, 10, 14);
    lv_obj_align(s_face.tear, LV_ALIGN_CENTER, -EYE_DX - 14, EYE_Y + EYE_H / 2 + 6);
    s_face.drool = drop_create(s_face.body, 9, 14);

    static const lv_font_t *const zf[3] = { &lv_font_montserrat_14, &lv_font_montserrat_20, &lv_font_montserrat_28 };
    for (int i = 0; i < 3; i++) {
        s_face.zzz[i] = lv_label_create(parent);
        lv_label_set_text(s_face.zzz[i], "z");
        lv_obj_set_style_text_font(s_face.zzz[i], zf[i], 0);
        lv_obj_set_style_text_color(s_face.zzz[i], lv_color_hex(PET_COLOR_ZZZ), 0);
        lv_obj_set_hidden(s_face.zzz[i], true);
    }

    egg_create(parent);
    care_create(parent);

    s_face.expr = UI_EXPR_NEUTRAL;
    s_face.cur = s_face.from = s_face.to = k_expr[UI_EXPR_NEUTRAL];

    const uint32_t now = lv_tick_get();
    s_face.next_blink_ms = now + (uint32_t)rnd_range(BLINK_GAP_MIN_MS, BLINK_GAP_MAX_MS);
    s_face.next_look_ms = now + (uint32_t)rnd_range(LOOK_GAP_MIN_MS, LOOK_GAP_MAX_MS);

    lv_obj_set_clickable(parent, true);
    lv_obj_add_event_cb(parent, on_touch, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(parent, on_touch, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(parent, on_touch, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(parent, on_touch, LV_EVENT_PRESS_LOST, NULL);
    s_frame_timer = lv_timer_create(ui_face_tick, FRAME_MS, NULL);
    ui_face_tick(NULL);
}

void ui_face_set_care(int poops, unsigned needs)
{
    for (int i = 0; i < MAX_POOPS; i++) {
        lv_obj_set_hidden(s_poop[i], i >= poops);
    }
    int t = 0;
    for (size_t n = 0; n < sizeof(k_needs) / sizeof(k_needs[0]) && t < MAX_NEED_TAGS; n++) {
        if (needs & k_needs[n].flag) {
            lv_label_set_text(s_need_tag[t], k_needs[n].text);
            lv_obj_set_style_bg_color(s_need_tag[t], lv_color_hex(k_needs[n].color), 0);
            lv_obj_set_hidden(s_need_tag[t], false);
            t++;
        }
    }
    for (; t < MAX_NEED_TAGS; t++) {
        lv_obj_set_hidden(s_need_tag[t], true);
    }
}

void ui_face_set_slow(bool slow)
{
    if (s_frame_timer != NULL) {
        lv_timer_set_period(s_frame_timer, slow ? FRAME_SLOW_MS : FRAME_MS);
    }
}

/* ------------------------------------------------------------------ expression API */

void ui_face_set_expression_ms(ui_expr_t expr, uint32_t blend_ms)
{
    if (expr >= UI_EXPR_COUNT || expr == s_face.expr) {
        return;
    }
    s_face.expr = expr;
    s_face.from = s_face.cur;
    s_face.to = k_expr[expr];
    s_face.blend_start_ms = lv_tick_get();
    s_face.blend_ms = blend_ms > 0 ? blend_ms : 1;
    s_face.blending = true;
}

void ui_face_set_expression(ui_expr_t expr)
{
    ui_face_set_expression_ms(expr, BLEND_MS);
}

ui_expr_t ui_face_get_expression(void)
{
    return s_face.expr;
}

const char *ui_face_expr_name(ui_expr_t expr)
{
    return expr < UI_EXPR_COUNT ? k_expr_name[expr] : "?";
}

/* ------------------------------------------------------------------ per-frame update */

static float blink_amount(uint32_t t)
{
    if (t < BLINK_CLOSE_MS) {
        return (float)t / BLINK_CLOSE_MS;
    }
    t -= BLINK_CLOSE_MS;
    if (t < BLINK_HOLD_MS) {
        return 1.0f;
    }
    t -= BLINK_HOLD_MS;
    if (t < BLINK_OPEN_MS) {
        return 1.0f - (float)t / BLINK_OPEN_MS;
    }
    return 0.0f;
}

static void update_params(uint32_t now)
{
    if (!s_face.blending) {
        return;
    }
    float t = (float)(now - s_face.blend_start_ms) / (float)s_face.blend_ms;
    if (t >= 1.0f) {
        t = 1.0f;
        s_face.blending = false;
    }
    const float e = ease_in_out(t);
    const expr_params_t *a = &s_face.from, *b = &s_face.to;
    expr_params_t *c = &s_face.cur;
    c->lid = lerpf(a->lid, b->lid, e);
    c->brow = lerpf(a->brow, b->brow, e);
    c->eye_h = lerpf(a->eye_h, b->eye_h, e);
    c->pupil = lerpf(a->pupil, b->pupil, e);
    c->gaze_y = lerpf(a->gaze_y, b->gaze_y, e);
    c->curve = lerpf(a->curve, b->curve, e);
    c->open = lerpf(a->open, b->open, e);
    c->cheek = lerpf(a->cheek, b->cheek, e);
    c->body = lerp_rgb(a->body, b->body, e);
    c->extras = t < 0.5f ? a->extras : b->extras;
    c->idle = b->idle;
}

static float update_blink(uint32_t now, bool allowed)
{
    if (!s_face.blinking && allowed && (int32_t)(now - s_face.next_blink_ms) >= 0) {
        s_face.blinking = true;
        s_face.blink_start_ms = now;
    }
    if (!s_face.blinking) {
        return 0.0f;
    }
    const uint32_t t = now - s_face.blink_start_ms;
    if (t >= BLINK_CLOSE_MS + BLINK_HOLD_MS + BLINK_OPEN_MS) {
        s_face.blinking = false;
        const bool twice = rnd_range(0, 99) < BLINK_DOUBLE_PCT;
        s_face.next_blink_ms =
            now + (twice ? BLINK_DOUBLE_GAP : (uint32_t)rnd_range(BLINK_GAP_MIN_MS, BLINK_GAP_MAX_MS));
        return 0.0f;
    }
    return blink_amount(t);
}

static void update_look(uint32_t now, bool allowed)
{
    float ease = LOOK_EASE;
    if (s_face.finger_down) {
        /* Each eye looks at the finger on its own (close to the face -> slightly cross-eyed). */
        for (int i = 0; i < 2; i++) {
            lv_area_t a;
            lv_obj_get_coords(s_face.eye[i].white, &a);
            const float dx = (float)(s_face.finger.x - (a.x1 + a.x2) / 2);
            const float dy = (float)(s_face.finger.y - (a.y1 + a.y2) / 2);
            s_face.target_x[i] = clampf(dx * FOLLOW_GAIN, -LOOK_MAX_X, LOOK_MAX_X);
            s_face.target_y[i] = clampf(dy * FOLLOW_GAIN, -LOOK_MAX_Y, LOOK_MAX_Y);
        }
        ease = FOLLOW_EASE;
        s_face.next_look_ms = now + LOOK_GAP_MIN_MS; /* after release, stay a moment before glancing */
    } else if ((int32_t)(now - s_face.next_look_ms) >= 0 || !allowed) {
        float tx = 0, ty = 0;
        if (allowed && rnd_range(0, 99) >= LOOK_CENTER_PCT) {
            tx = (float)rnd_range(-LOOK_MAX_X, LOOK_MAX_X);
            ty = (float)rnd_range(-LOOK_MAX_Y, LOOK_MAX_Y);
        }
        for (int i = 0; i < 2; i++) {
            s_face.target_x[i] = tx;
            s_face.target_y[i] = ty;
        }
        s_face.next_look_ms = now + (uint32_t)rnd_range(LOOK_GAP_MIN_MS, LOOK_GAP_MAX_MS);
    }
    for (int i = 0; i < 2; i++) {
        s_face.look_x[i] += (s_face.target_x[i] - s_face.look_x[i]) * ease;
        s_face.look_y[i] += (s_face.target_y[i] - s_face.look_y[i]) * ease;
    }
}

static void on_touch(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) {
        lv_indev_t *indev = lv_indev_active();
        if (indev != NULL) {
            lv_indev_get_point(indev, &s_face.finger);
            s_face.finger_down = true;
        }
    } else {
        s_face.finger_down = false;
    }
}

/* Setters that skip LVGL calls when nothing changed (keeps redraw areas small). */
static void set_y(lv_obj_t *o, int32_t y)
{
    if (lv_obj_get_y(o) != y) {
        lv_obj_set_y(o, y);
    }
}

static void align(lv_obj_t *o, lv_align_t a, int32_t x, int32_t y)
{
    if (lv_obj_get_style_align(o, 0) != a || lv_obj_get_style_x(o, 0) != x || lv_obj_get_style_y(o, 0) != y) {
        lv_obj_align(o, a, x, y);
    }
}

static void set_pos(lv_obj_t *o, int32_t x, int32_t y)
{
    if (lv_obj_get_style_x(o, 0) != x || lv_obj_get_style_y(o, 0) != y) {
        lv_obj_set_pos(o, x, y);
    }
}

static void set_arc(lv_obj_t *a, int32_t start, int32_t end)
{
    start = (start % 360 + 360) % 360;
    end = (end % 360 + 360) % 360;
    if ((int32_t)lv_arc_get_angle_start(a) != start || (int32_t)lv_arc_get_angle_end(a) != end) {
        lv_arc_set_angles(a, start, end);
    }
}

static void set_arc_rotation(lv_obj_t *a, int32_t rot)
{
    if (lv_arc_get_rotation(a) != rot) {
        lv_arc_set_rotation(a, rot);
    }
}

static void set_text_opa(lv_obj_t *o, lv_opa_t opa)
{
    if (lv_obj_get_style_text_opa(o, 0) != opa) {
        lv_obj_set_style_text_opa(o, opa, 0);
    }
}

static void set_hidden(lv_obj_t *o, bool hidden)
{
    if (lv_obj_is_hidden(o) != hidden) {
        lv_obj_set_hidden(o, hidden);
    }
}

static void set_size(lv_obj_t *o, int32_t w, int32_t h)
{
    if (lv_obj_get_style_width(o, 0) != w || lv_obj_get_style_height(o, 0) != h) {
        lv_obj_set_size(o, w, h);
    }
}

static void set_bg(lv_obj_t *o, uint32_t rgb)
{
    const lv_color_t c = lv_color_hex(rgb);
    if (!lv_color_eq(lv_obj_get_style_bg_color(o, 0), c)) {
        lv_obj_set_style_bg_color(o, c, 0);
    }
}

static void draw_eyes(const expr_params_t *p, float blink, uint32_t now)
{
    const int eh = (int)lroundf(EYE_H * p->eye_h);
    const float closed = clampf(fmaxf(p->lid, blink), 0.0f, 1.0f);
    const bool shut = closed >= SHUT_FROM;
    const int pd = (int)lroundf(PUPIL_D * p->pupil);
    const int max_x = (EYE_W - pd) / 2 - 4;
    const int max_y = (eh - pd) / 2 - 6;
    const bool hearts = p->extras & EX_HEARTS;
    const bool spirals = p->extras & EX_SPIRALS;
    const int32_t spin = (int32_t)((now * SPIRAL_DEG_PER_S / 1000) % 360);

    for (int i = 0; i < 2; i++) {
        eye_t *e = &s_face.eye[i];
        const int side = i == 0 ? -1 : 1;
        const int px = (int)lroundf(clampf(s_face.look_x[i], (float)-max_x, (float)max_x));
        const int py = (int)lroundf(clampf(s_face.look_y[i] + p->gaze_y, (float)-max_y, (float)max_y));
        if (lv_obj_get_style_height(e->white, 0) != eh) {
            lv_obj_set_height(e->white, eh);
            align(e->white, LV_ALIGN_CENTER, side * EYE_DX, EYE_Y);
        }

        set_hidden(e->pupil, hearts || spirals);
        if (!hearts && !spirals) {
            set_size(e->pupil, pd, pd);
            align(e->pupil, LV_ALIGN_CENTER, px, 4 + py);
        }
        set_hidden(e->heart, !hearts);
        if (hearts) {
            /* little heartbeat bob */
            align(e->heart, LV_ALIGN_CENTER, px / 2, 2 + ((now / 300) % 2 ? -1 : 1));
        }
        for (int k = 0; k < 3; k++) {
            set_hidden(e->spiral[k], !spirals);
            if (spirals) {
                set_arc_rotation(e->spiral[k], (int32_t)((side * spin + k * 120 + 360) % 360));
            }
        }

        /* Lid: left eye tilts +brow, right eye -brow (mirror), so + brings the inner corners down. */
        const int32_t rot = (int32_t)lroundf(side * -p->brow * 10.0f);
        if (lv_obj_get_style_transform_rotation(e->lid, 0) != rot) {
            lv_obj_set_style_transform_rotation(e->lid, rot, 0);
        }
        /* Lid: its bottom edge is the closure line, measured from the eye top. */
        const bool lid_visible = closed > 0.01f || p->brow != 0.0f;
        set_hidden(e->lid, !lid_visible);
        if (lid_visible) {
            set_size(e->lid, LID_W, eh);
            if (lv_obj_get_style_transform_pivot_y(e->lid, 0) != eh) {
                lv_obj_set_style_transform_pivot_x(e->lid, LID_W / 2, 0);
                lv_obj_set_style_transform_pivot_y(e->lid, eh, 0);
            }
            set_pos(e->lid, -(LID_W - EYE_W) / 2 - EYE_RIM, -eh + (int32_t)lroundf(closed * eh) - EYE_RIM);
        }
        set_bg(e->lid, p->body);
        /* Clipping to the eye's oval makes LVGL render the eye through a layer: costly when
         * something inside changes every frame (spirals). Only clip while lid or pupil can
         * cross the edge. */
        const bool clip = lid_visible || !spirals;
        if (lv_obj_get_style_clip_corner(e->white, 0) != clip) {
            lv_obj_set_style_clip_corner(e->white, clip, 0);
        }
        const lv_color_t rim = lv_color_hex(p->body);
        if (!lv_color_eq(lv_obj_get_style_border_color(e->white, 0), rim)) {
            lv_obj_set_style_border_color(e->white, rim, 0);
        }
        set_hidden(e->shut, !shut);
    }
}

static void draw_mouth(const expr_params_t *p, uint32_t now)
{
    float open = p->open;
    if (p->extras & EX_TALK) {
        /* Two sines make an irregular chatter until a real audio level drives it (Phase 7). */
        const float t = (float)now / 1000.0f;
        open = 0.15f + 0.55f * fabsf(sinf(t * 9.0f) * 0.7f + sinf(t * 5.3f) * 0.3f);
    }

    if (open < 0.08f) {
        set_hidden(s_face.mouth_open, true);
        set_hidden(s_face.mouth_line, false);
        /* Closed mouth: an arc whose span and radius give the curve; chord centred on MOUTH_Y. */
        float c = p->curve;
        if (fabsf(c) < 0.08f) {
            c = c < 0 ? -0.08f : 0.08f;
        }
        const float span = 30.0f + 120.0f * fabsf(c);               /* degrees */
        const float half = span * 0.5f * (float)M_PI / 180.0f;
        int r = (int)lroundf((MOUTH_W * 0.5f) / sinf(half));
        if (r > 200) {
            r = 200;
        }
        const int cy = (int)lroundf(c > 0 ? MOUTH_Y - r * cosf(half) : MOUTH_Y + r * cosf(half));
        const int mid = c > 0 ? 90 : 270;
        set_size(s_face.mouth_line, 2 * r, 2 * r);
        set_arc(s_face.mouth_line, (int32_t)lroundf(mid - span / 2), (int32_t)lroundf(mid + span / 2));
        align(s_face.mouth_line, LV_ALIGN_CENTER, 0, cy);
    } else {
        set_hidden(s_face.mouth_line, true);
        set_hidden(s_face.mouth_open, false);
        const int w = (int)lroundf(22.0f + 18.0f * open + 10.0f * fmaxf(p->curve, 0.0f));
        const int h = (int)lroundf(6.0f + 30.0f * open);
        set_size(s_face.mouth_open, w, h);
        align(s_face.mouth_open, LV_ALIGN_CENTER, 0, MOUTH_Y + h / 2 - 4);
        /* Smiling: the oval is up to twice as tall and shifted up, so the box shows only its
         * bottom half -> flat top, round bottom (a "D" laugh). Not smiling: a plain oval "O". */
        const float smile = clampf(p->curve, 0.0f, 1.0f);
        const int sh = (int)lroundf(h * (1.0f + smile));
        set_size(s_face.mouth_shape, w, sh);
        set_y(s_face.mouth_shape, -(sh - h));
        set_size(s_face.tongue, (int)(w * 0.7f), (int)(sh * 0.45f));
        align(s_face.tongue, LV_ALIGN_BOTTOM_MID, 0, (int)(sh * 0.15f));
    }

    set_hidden(s_face.drool, !(p->extras & EX_DROOL));
    if (p->extras & EX_DROOL) {
        const int drip = (int)((now / 120) % 6);
        align(s_face.drool, LV_ALIGN_CENTER, 14, MOUTH_Y + 16 + drip);
    }
}

static void draw_extras(const expr_params_t *p, uint32_t now)
{
    for (int i = 0; i < 2; i++) {
        const lv_opa_t opa = (lv_opa_t)lroundf(p->cheek * LV_OPA_COVER);
        if (lv_obj_get_style_bg_opa(s_face.cheek[i], 0) != opa) {
            lv_obj_set_style_bg_opa(s_face.cheek[i], opa, 0);
        }
    }
    set_bg(s_face.body, p->body);

    set_hidden(s_face.sweat, !(p->extras & EX_SWEAT));
    set_hidden(s_face.tear, !(p->extras & EX_TEAR));
    if (p->extras & EX_TEAR) {
        const int fall = (int)((now / 80) % 20);
        const int eh = (int)lroundf(EYE_H * p->eye_h);
        align(s_face.tear, LV_ALIGN_CENTER, -EYE_DX - 14, EYE_Y + eh / 2 + 6 + fall);
    }

    const bool z = p->extras & EX_ZZZ;
    for (int i = 0; i < 3; i++) {
        set_hidden(s_face.zzz[i], !z);
        if (z) {
            /* Each z rises and fades, staggered by a third of the period */
            const uint32_t t = (now + (uint32_t)i * ZZZ_PERIOD_MS / 3) % ZZZ_PERIOD_MS;
            const float f = (float)t / ZZZ_PERIOD_MS;
            set_pos(s_face.zzz[i], 168 + (int)(f * 40.0f), 50 - (int)(f * 46.0f));
            set_text_opa(s_face.zzz[i], (lv_opa_t)lroundf((1.0f - f) * 255.0f));
        }
    }
}

static void draw_body(const expr_params_t *p, uint32_t now)
{
    const bool asleep = (p->idle & IDLE_BLINK) == 0 && (p->extras & EX_ZZZ);
    const uint32_t period = asleep ? BREATH_PERIOD_MS * 3 / 2 : BREATH_PERIOD_MS;
    const int amp = asleep ? BREATH_AMP_PX + 1 : BREATH_AMP_PX;
    const int32_t phase = (int32_t)((now % period) * 360 / period);
    const int breath = (int)((lv_trigo_sin((int16_t)phase) * amp) / 32767);
    if (lv_obj_get_style_height(s_face.body, 0) != BODY_H + breath) {
        lv_obj_set_height(s_face.body, BODY_H + breath);
        align(s_face.body, LV_ALIGN_CENTER, 0, BODY_Y - breath / 2);
    }
}

/* Egg mode: hides the creature, shows the egg. Returns true while the egg is shown. */
static bool draw_egg(const expr_params_t *p, uint32_t now)
{
    const bool egg = p->extras & EX_EGG;
    set_hidden(s_face.egg, !egg);
    set_hidden(s_face.egg_shadow, !egg);
    set_hidden(s_face.body, egg);
    if (!egg) {
        return false;
    }
    for (int i = 0; i < 3; i++) {
        set_hidden(s_face.zzz[i], true);
    }
    set_hidden(s_face.crack[0], s_face.egg_progress < 0.5f);
    set_hidden(s_face.crack[1], s_face.egg_progress < 0.8f);

    /* Wiggle now and then, more often close to hatching: shift left-right-left-centre. */
    if ((int32_t)(now - s_face.egg_next_wobble) >= 0) {
        s_face.egg_wobble_start = now;
        const int32_t gap = EGG_GAP_MAX_MS - (int32_t)((EGG_GAP_MAX_MS - EGG_GAP_MIN_MS) * s_face.egg_progress);
        s_face.egg_next_wobble = now + EGG_WOBBLE_MS + (uint32_t)rnd_range(gap / 2, gap);
    }
    int dx = 0;
    const uint32_t t = now - s_face.egg_wobble_start;
    if (t < EGG_WOBBLE_MS) {
        const int32_t deg = (int32_t)(t * 720 / EGG_WOBBLE_MS);    /* two swings */
        dx = (int)(lv_trigo_sin((int16_t)(deg % 360)) * EGG_WOBBLE_PX / 32767);
    }
    align(s_face.egg, LV_ALIGN_CENTER, dx, EGG_Y);
    return true;
}

static void ui_face_tick(lv_timer_t *timer)
{
    (void)timer;
    const uint32_t now = lv_tick_get();
    update_params(now);
    const expr_params_t *p = &s_face.cur;
    if (draw_egg(p, now)) {
        return;
    }
    const float blink = update_blink(now, p->idle & IDLE_BLINK);
    update_look(now, p->idle & IDLE_LOOK);

    draw_body(p, now);
    draw_eyes(p, blink, now);
    draw_mouth(p, now);
    draw_extras(p, now);
}
