#include "snack_game.h"

#include <math.h>
#include <string.h>

static uint32_t rnd(snack_game_t *g)
{
    uint32_t x = g->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g->rng = x;
    return x;
}

void snack_game_start(snack_game_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->phase = SG_COUNTDOWN;
    g->player_x = (SG_W - SG_PLAYER_W) / 2.0f;
    g->lives = SG_LIVES;
    g->rng = seed ? seed : 1;
}

/* 0 at the start of the round, 1 at the end */
static float progress(const snack_game_t *g)
{
    return g->phase == SG_PLAYING ? (float)g->t_ms / SG_ROUND_MS : 0.0f;
}

static void spawn(snack_game_t *g)
{
    for (int i = 0; i < SG_MAX_ITEMS; i++) {
        sg_item_t *it = &g->items[i];
        if (it->kind == SG_ITEM_NONE) {
            it->kind = (rnd(g) % 100) < SG_BAD_PCT ? SG_ITEM_STINKY : SG_ITEM_COOKIE;
            it->x = (float)(rnd(g) % (SG_W - SG_ITEM_D));
            it->y = -SG_ITEM_D;
            const float p = progress(g);
            it->vy = SG_FALL_START + (SG_FALL_END - SG_FALL_START) * p + (float)(rnd(g) % 30);
            return;
        }
    }
}

unsigned snack_game_update(snack_game_t *g, uint32_t dt_ms, float tilt_x)
{
    unsigned ev = SG_EV_NONE;
    if (g->phase == SG_OVER) {
        return ev;
    }
    g->t_ms += dt_ms;
    if (g->phase == SG_COUNTDOWN) {
        if (g->t_ms >= SG_COUNTDOWN_MS) {
            g->phase = SG_PLAYING;
            g->t_ms = 0;
            g->next_spawn_ms = 0;
            ev |= SG_EV_START;
        }
        return ev;
    }

    const float dt = (float)dt_ms / 1000.0f;
    /* Player: slides downhill (left edge down = +X reading = move left) */
    if (fabsf(tilt_x) > SG_DEADZONE) {
        g->player_x -= tilt_x * SG_SPEED_PX_S * dt;
    }
    if (g->player_x < 0.0f) {
        g->player_x = 0.0f;
    } else if (g->player_x > SG_W - SG_PLAYER_W) {
        g->player_x = SG_W - SG_PLAYER_W;
    }

    if (g->t_ms >= g->next_spawn_ms) {
        spawn(g);
        const float p = progress(g);
        g->next_spawn_ms = g->t_ms + (uint32_t)(SG_SPAWN_START_MS - (SG_SPAWN_START_MS - SG_SPAWN_END_MS) * p);
    }

    for (int i = 0; i < SG_MAX_ITEMS; i++) {
        sg_item_t *it = &g->items[i];
        if (it->kind == SG_ITEM_NONE) {
            continue;
        }
        it->y += it->vy * dt;
        const bool reach = it->y + SG_ITEM_D >= SG_PLAYER_Y && it->y <= SG_PLAYER_Y + 10;
        const bool over = it->x + SG_ITEM_D > g->player_x && it->x < g->player_x + SG_PLAYER_W;
        if (reach && over) {
            if (it->kind == SG_ITEM_COOKIE) {
                g->score++;
                ev |= SG_EV_CAUGHT;
            } else {
                g->lives--;
                ev |= SG_EV_OUCH;
            }
            it->kind = SG_ITEM_NONE;
        } else if (it->y > SG_H) {
            it->kind = SG_ITEM_NONE; /* missed: no penalty */
        }
    }

    if (g->lives <= 0 || g->t_ms >= SG_ROUND_MS) {
        g->phase = SG_OVER;
        g->t_ms = 0;
        ev |= SG_EV_OVER;
    }
    return ev;
}

int snack_game_seconds_left(const snack_game_t *g)
{
    if (g->phase == SG_COUNTDOWN) {
        return SG_ROUND_MS / 1000;
    }
    if (g->phase == SG_OVER) {
        return 0;
    }
    return (int)((SG_ROUND_MS - g->t_ms + 999) / 1000);
}

int snack_game_countdown(const snack_game_t *g)
{
    if (g->phase != SG_COUNTDOWN) {
        return 0;
    }
    return 3 - (int)(g->t_ms * 3 / SG_COUNTDOWN_MS);
}
