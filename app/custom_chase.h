#ifndef CUSTOM_CHASE_H
#define CUSTOM_CHASE_H

#include "ht32.h"
#include "custom_keys.h"

#ifndef CUSTOM_CHASE
#define CUSTOM_CHASE 0
#endif

#if CUSTOM_CHASE
#if !CUSTOM_KEYS
#error "CUSTOM_CHASE requires CUSTOM_KEYS"
#endif

#define CHASE_TILE_SIZE 16u
#define CHASE_TILE_BYTES (CHASE_TILE_SIZE * CHASE_TILE_SIZE * 2u)
#define CHASE_RUNNER_WIDTH 52u
#define CHASE_RUNNER_HEIGHT 44u

typedef struct {
  u16 x, y, right, bottom;
} ChaseRect;

typedef struct {
  u32 pixels;
  s16 x, y;
  u8 mirror;
} ChasePose;

void Chase_Load(int skin_ready);
int Chase_Active(void);
void Chase_Draw(u16 total, u16 remaining, int running, int finished, int idle, u32 now);
void Chase_DrawCountUp(u32 seconds, int running, int idle, u32 now);
void UI_DrawChaseTile(u32 address, u16 x, u16 y, ChaseRect skip, const ChasePose poses[2]);
#endif
#endif
