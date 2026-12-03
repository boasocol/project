#include "custom_seasons.h"

#if CUSTOM_SEASONS
#include "flash_read.h"
#include "ui.h"
#include "stdio.h"

/* SEAS v1, synchronized with ui-skin/tools/build_seasons.py. */
typedef struct {
  u32 timer_backgrounds[4];       /* 0 = the regular countdown background */
  u16 alarm_dim_digits;
  u16 alarm_dim_colon;
  u16 seconds_xy[4][2];
} SeasonsLayout;

_Static_assert(sizeof(SeasonsLayout) == 36u, "SEAS v1 payload size");

static SeasonsLayout layout;
static u8 layout_ready;
static u8 active;
static u8 timer_season;
static u8 timer_bubble_id;
static char timer_bubble[64];

int Seasons_ReadLayout(void)
{
  layout_ready = 0;
  active = 0;
  timer_season = 0;
  timer_bubble_id = 0xFFu;
  int status = UI_ReadLayout(0x600u, "SEAS", &layout, sizeof(layout));
  if (status == 1) return 0;
  if (status != 0)
  {
    printf("[UI] SEAS invalid layout\r\n");
    return 0;
  }
  const int compact = layout.timer_backgrounds[1] == SEASONS_COMPACT_BACKGROUND_START;
  const u32 capacity = compact ? SEASONS_COMPACT_FLASH_BYTES : SEASONS_FLASH_BYTES;
  if (Flash_CapacityBytes() < capacity)
  {
    printf("[UI] SEAS requires %u MiB Flash\r\n", (unsigned)(capacity >> 20));
    return 0;
  }
  if (layout.timer_backgrounds[0] != 0u ||
      (u32)layout.alarm_dim_digits + 9u >= UI_SpriteCount() ||
      layout.alarm_dim_colon >= UI_SpriteCount()) return 0;
  u32 address = compact ? SEASONS_COMPACT_BACKGROUND_START : SEASONS_BACKGROUND_START;
  for (unsigned i = 0; i < 4u; ++i)
  {
    if (layout.seconds_xy[i][0] + SEASONS_SECOND_WIDTH > 320u ||
        layout.seconds_xy[i][1] + SEASONS_SECOND_HEIGHT > 240u) return 0;
    if (i == 0u) continue;
    if (layout.timer_backgrounds[i] != address) return 0;
    address += UI_SCREEN_BYTES;
  }
  layout_ready = 1;
  return 1;
}

void Seasons_Activate(int skin_ready)
{
  active = layout_ready && skin_ready;
  if (active) printf("[UI] SEAS flash (4 timer backgrounds)\r\n");
}

int Seasons_Active(void) { return active; }

int Seasons_SelectTimerBackground(u32 elapsed, u32 duration)
{
  if (!active) return 0;
  unsigned next = 0u;
  if (duration != 0u) next = elapsed >= duration ? 3u : elapsed * 4u / duration;
  if (timer_season == next) return 0;
  timer_season = (u8)next;
  return 1;
}

u32 Seasons_TimerBackground(void)
{
  return active ? layout.timer_backgrounds[timer_season] : 0u;
}

const char *Seasons_TimerBubble(int counting_up, int finished, int idle)
{
  /* Records 0–8 predate the optional idle caption at index 9. */
  const u8 id = idle ? 9u : (finished ? 8u : timer_season + (counting_up ? 4u : 0u));
  if (id != timer_bubble_id)
  {
    const u32 address = 0x640u + (12u + sizeof(timer_bubble)) * id;
    timer_bubble_id = id;
    if (UI_ReadLayout(address, "SBUB", timer_bubble, sizeof(timer_bubble)) != 0)
      timer_bubble[0] = '\0';
    timer_bubble[sizeof(timer_bubble) - 1u] = '\0';
  }
  return timer_bubble[0] ? timer_bubble : NULL;
}

u16 Seasons_AlarmDimDigits(void) { return layout.alarm_dim_digits; }
u16 Seasons_AlarmDimColon(void) { return layout.alarm_dim_colon; }

void Seasons_TimerSecondPosition(u16 *x, u16 *y)
{
  *x = layout.seconds_xy[timer_season][0];
  *y = layout.seconds_xy[timer_season][1];
}
#endif
