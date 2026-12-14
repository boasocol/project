#include "custom_simple.h"

#if CUSTOM_SIMPLE
#include "ui.h"
#include <stdio.h>

#define PROGRESS_FRAMES 101u

typedef struct {
  u16 progress_first;
  u16 timer_labels_first;
  u16 alarm_face_first;
  u16 frame_ms[3][4];
} SimpleLayout;

_Static_assert(sizeof(SimpleLayout) == 30u, "SIMP v1 layout");

static SimpleLayout layout;
static u8 active;

static int has_sprites(u16 first, unsigned count)
{
  return (u32)first + count <= UI_SpriteCount();
}

void Simple_Load(int skin_ready)
{
  active = 0;
  if (!skin_ready || UI_ReadLayout(0x600u, "SIMP", &layout, sizeof(layout)) != 0 ||
      !has_sprites(layout.progress_first, PROGRESS_FRAMES) ||
      !has_sprites(layout.timer_labels_first, 4u) ||
      !has_sprites(layout.alarm_face_first, 2u))
    return;

  for (unsigned page = 0; page < 3u; ++page)
    for (unsigned state = 0; state < 4u; ++state)
      if (layout.frame_ms[page][state] < 20u || layout.frame_ms[page][state] > 2000u)
        return;

  active = 1;
  printf("[UI] SIMP flash (%u progress levels)\r\n", PROGRESS_FRAMES);
}

int Simple_Active(void)
{
  return active;
}

u16 Simple_RobotInterval(unsigned page, unsigned state)
{
  return page < 3u && state < 4u ? layout.frame_ms[page][state] : UI_CANI_MS_PER_FRAME;
}

void Simple_DrawTimerDecoration(const CountdownViewState *state)
{
  static u16 background = 0xFFFFu;
  static u8 mode = 0xFFu;
  static u8 shown_percent = 0xFFu;
  const int fresh = background != g_ui_bg_ver;

  if (fresh || mode != state->counting_up)
  {
    mode = state->counting_up;
    const u16 labels = layout.timer_labels_first + mode * 2u;
    UI_DrawSpriteAuto(labels);
    UI_DrawSpriteAuto(labels + 1u);
  }

  u32 percent = 0;
  if (!state->counting_up && state->total && state->seconds <= state->total)
    percent = (state->total - state->seconds) * 100u / state->total;

  if (fresh || shown_percent != percent)
  {
    shown_percent = (u8)percent;
    UI_DrawSpriteAuto(layout.progress_first + percent);
  }
  background = g_ui_bg_ver;
}

int Simple_ShowAlarmTime(int show_time)
{
  static u16 background = 0xFFFFu;
  static u8 was_visible = 1;
  const int fresh = background != g_ui_bg_ver;
  if (!show_time && (fresh || was_visible))
    UI_DrawSpriteAuto(layout.alarm_face_first);
  else if (show_time && !fresh && !was_visible)
    UI_DrawSpriteAuto(layout.alarm_face_first + 1u);

  background = g_ui_bg_ver;
  was_visible = show_time != 0;
  return show_time;
}
#endif

