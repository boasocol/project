#ifndef RACE_SCENE_H
#define RACE_SCENE_H

#include "ht32.h"
#include "custom_keys.h"

#ifndef CUSTOM_CHASE
#define CUSTOM_CHASE 0
#endif

#ifndef CUSTOM_CARTOON
#define CUSTOM_CARTOON 0
#endif

#define CUSTOM_RACE_SCENE (CUSTOM_CHASE || CUSTOM_CARTOON)

#if CUSTOM_RACE_SCENE
#if !CUSTOM_KEYS
#error "Race scene requires CUSTOM_KEYS"
#endif

#define RACE_TILE_SIZE 16u
#define RACE_TILE_BYTES (RACE_TILE_SIZE * RACE_TILE_SIZE * 2u)

typedef struct {
  u16 x, y, right, bottom;
} RaceRect;

void RaceScene_Load(int skin_ready);
int RaceScene_Active(void);
void RaceScene_Draw(u16 total, u16 remaining, int running, int finished, int idle, u32 now);
#if CUSTOM_CARTOON
u16 RaceScene_RobotInterval(unsigned page, unsigned state);
void RaceScene_DrawAlarmDays(unsigned days, int enabled);
#endif

void UI_DrawRaceTile(u32 address, u16 x, u16 y, RaceRect skip);
#endif
#endif
