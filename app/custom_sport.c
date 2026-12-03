#include "custom_sport.h"

#if CUSTOM_SPORT
#include "flash_read.h"
#include "ui.h"
#include "ui_skin.h"
#include <stdio.h>

typedef struct {
  u16 sprite, first_x, last_x, y;
  u16 frame_ms[3][4];
} SportLayout;

_Static_assert(sizeof(SportLayout) == 32u, "BOAT v1 layout");

static SportLayout layout;
static u8 active;
static u16 boat_width, boat_height;
static u16 shown_x = 0xFFFFu, shown_background;
static u16 sampled_total, sampled_remaining, fraction_ms;
static u32 sampled_ms;
static u8 was_running;

void Sport_Load(int skin_ready)
{
  active = 0;
  if (!skin_ready || UI_ReadLayout(0x600u, "BOAT", &layout, sizeof(layout)) != 0 ||
      layout.sprite >= UI_SpriteCount())
    return;

  u8 size[4];
  Flash_Read(UI_SPR_OFF + 16u + 16u * layout.sprite, size, sizeof(size));
  boat_width = (u16)(size[0] | (size[1] << 8));
  boat_height = (u16)(size[2] | (size[3] << 8));
  if (!boat_width || !boat_height || layout.first_x >= layout.last_x ||
      (u32)layout.last_x + boat_width > 320u || (u32)layout.y + boat_height > 240u)
    return;
  for (unsigned page = 0; page < 3u; ++page)
    for (unsigned state = 0; state < 4u; ++state)
      if (layout.frame_ms[page][state] < 10u || layout.frame_ms[page][state] > 2000u)
        return;
  shown_x = 0xFFFFu;
  active = 1;
  printf("[UI] BOAT flash (%u -> %u)\r\n", (unsigned)layout.first_x, (unsigned)layout.last_x);
}

int Sport_Active(void)
{
  return active;
}

u16 Sport_FrameInterval(unsigned page, unsigned state)
{
  return page < 3u && state < 4u ? layout.frame_ms[page][state] : UI_CANI_MS_PER_FRAME;
}

static u16 boat_x(u16 total, u16 remaining, int running, int finished, int idle, u32 now)
{
  if (idle || !total || remaining > total)
  {
    sampled_total = 0;
    was_running = 0;
    return layout.first_x;
  }
  if (finished) return layout.last_x;

  if (total != sampled_total || remaining != sampled_remaining)
  {
    sampled_total = total;
    sampled_remaining = remaining;
    sampled_ms = now;
    fraction_ms = 0;
  }
  if (running)
  {
    if (!was_running) sampled_ms = now - fraction_ms;
    const u32 age = now - sampled_ms;
    fraction_ms = age < 1000u ? (u16)age : 999u;
  }
  was_running = running != 0;
  const u32 elapsed = (u32)(total - remaining) * 1000u + fraction_ms;
  const u32 duration = (u32)total * 1000u;
  const u32 distance = (u32)layout.last_x - layout.first_x;
  if (elapsed >= duration) return layout.last_x;
  return (u16)(layout.first_x + ((u64)elapsed * distance) / duration);
}

void Sport_DrawBoat(u16 total, u16 remaining, int running, int finished, int idle, u32 now)
{
  if (!active) return;
  const u16 next = boat_x(total, remaining, running, finished, idle, now);
  const u16 previous = shown_background == g_ui_bg_ver ? shown_x : 0xFFFFu;
  if (previous == next) return;

  UI_DrawSprite(layout.sprite, next, layout.y);
  if (previous != 0xFFFFu)
  {
    /* Drawing the new sprite restores its own transparent pixels. Clear only
       the old strip outside the new rectangle. */
    const u16 shift = next > previous ? next - previous : previous - next;
    const u16 width = shift < boat_width ? shift : boat_width;
    const u16 x = next > previous ? previous : previous + boat_width - width;
    Skin_Clear((SkinRect){x, layout.y, width, boat_height});
  }
  shown_x = next;
  shown_background = g_ui_bg_ver;
}
#endif
