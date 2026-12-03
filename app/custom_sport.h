#ifndef CUSTOM_SPORT_H
#define CUSTOM_SPORT_H

#include "ht32.h"
#include "custom_keys.h"

#ifndef CUSTOM_SPORT
#define CUSTOM_SPORT 0
#endif

#if CUSTOM_SPORT
#if !CUSTOM_KEYS
#error "CUSTOM_SPORT requires CUSTOM_KEYS"
#endif

void Sport_Load(int skin_ready);
int Sport_Active(void);
u16 Sport_FrameInterval(unsigned page, unsigned state);
void Sport_DrawBoat(u16 total, u16 remaining, int running, int finished, int idle, u32 now);
#endif

#endif
