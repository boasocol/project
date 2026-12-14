#ifndef CUSTOM_SIMPLE_H
#define CUSTOM_SIMPLE_H

#include "countdown_view.h"

#if CUSTOM_SIMPLE
#if !CUSTOM_KEYS
#error "CUSTOM_SIMPLE requires CUSTOM_KEYS"
#endif

void Simple_Load(int skin_ready);
int Simple_Active(void);
u16 Simple_RobotInterval(unsigned page, unsigned state);
void Simple_DrawTimerDecoration(const CountdownViewState *state);
int Simple_ShowAlarmTime(int show_time);
#endif

#endif

