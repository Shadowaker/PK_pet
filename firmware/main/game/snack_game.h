#pragma once

/* "Catch the snack": tilt to move Mochi along the bottom, catch cookies, dodge stinky blobs.
 * Pure C game logic (host tests in tests/pet_host/test_snack_game.c); ui/ui_game.c draws it. */

#include <stdbool.h>
#include <stdint.h>

#define SG_W                240
#define SG_H                240
#define SG_PLAYER_W         44
#define SG_PLAYER_Y         196     /* top of the player */
#define SG_ITEM_D           20
#define SG_MAX_ITEMS        8
#define SG_LIVES            3
#define SG_COUNTDOWN_MS     2400    /* 3, 2, 1 */
#define SG_ROUND_MS         40000
#define SG_SPEED_PX_S       300.0f  /* player speed at 1 g of tilt */
#define SG_DEADZONE         0.06f   /* ignore tiny tilts */
#define SG_FALL_START       70.0f   /* px/s at the start ... */
#define SG_FALL_END         170.0f  /* ... and at the end of the round */
#define SG_SPAWN_START_MS   900
#define SG_SPAWN_END_MS     450
#define SG_BAD_PCT          30

typedef enum { SG_COUNTDOWN, SG_PLAYING, SG_OVER } sg_phase_t;
typedef enum { SG_ITEM_NONE, SG_ITEM_COOKIE, SG_ITEM_STINKY } sg_item_kind_t;

typedef struct {
    uint8_t kind;          /* sg_item_kind_t */
    float x, y;            /* top-left */
    float vy;
} sg_item_t;

typedef enum {
    SG_EV_NONE    = 0,
    SG_EV_CAUGHT  = 1 << 0,
    SG_EV_OUCH    = 1 << 1,
    SG_EV_START   = 1 << 2,
    SG_EV_OVER    = 1 << 3,
} sg_event_t;

typedef struct {
    sg_phase_t phase;
    uint32_t t_ms;         /* time in the current phase */
    float player_x;        /* left edge */
    sg_item_t items[SG_MAX_ITEMS];
    int score;
    int lives;
    uint32_t next_spawn_ms;
    uint32_t rng;
} snack_game_t;

void snack_game_start(snack_game_t *g, uint32_t seed);

/* Advance by dt_ms. tilt_x = screen-frame accel X in g (+ = left edge down: Mochi slides left).
 * Returns SG_EV_* flags for what happened during this step. */
unsigned snack_game_update(snack_game_t *g, uint32_t dt_ms, float tilt_x);

/* Seconds left in the round (0 when over), countdown number 3..1 during the countdown. */
int snack_game_seconds_left(const snack_game_t *g);
int snack_game_countdown(const snack_game_t *g);
