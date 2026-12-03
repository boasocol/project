#ifndef CUSTOM_SEASONS_H
#define CUSTOM_SEASONS_H

#include "ht32.h"
#include "custom_keys.h"

#ifndef CUSTOM_SEASONS
#define CUSTOM_SEASONS 0
#endif

#if CUSTOM_SEASONS
#if !CUSTOM_KEYS
#error "CUSTOM_SEASONS requires CUSTOM_KEYS"
#endif

#define SEASONS_FLASH_BYTES 0x800000u
#define SEASONS_BACKGROUND_START 0x600000u
#define SEASONS_COMPACT_FLASH_BYTES 0x200000u
#define SEASONS_COMPACT_BACKGROUND_START 0x72000u
#define SEASONS_SECOND_WIDTH 28u
#define SEASONS_SECOND_HEIGHT 23u
#define SEASONS_COUNTUP_LIMIT_S (120u * 60u)

int Seasons_ReadLayout(void);
void Seasons_Activate(int skin_ready);
int Seasons_Active(void);
int Seasons_SelectTimerBackground(u32 elapsed, u32 duration);
u32 Seasons_TimerBackground(void);
const char *Seasons_TimerBubble(int counting_up, int finished, int idle);
u16 Seasons_AlarmDimDigits(void);
u16 Seasons_AlarmDimColon(void);
void Seasons_TimerSecondPosition(u16 *x, u16 *y);
#endif

#endif
