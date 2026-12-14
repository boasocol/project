#include "race_scene.h"

#if CUSTOM_RACE_SCENE
#include "flash_read.h"
#include "ui.h"
#include <stdio.h>
#include <string.h>

#define TILES_X (320u / RACE_TILE_SIZE)
#define TILES_Y (240u / RACE_TILE_SIZE)
#define MAP_BYTES (TILES_X * TILES_Y * sizeof(u16))
#define NO_FRAME 0xFFFFu

/* Each frame maps the grid to deduplicated RGB565 tiles. */
typedef struct {
  u32 maps;
  u32 tiles;
  u16 frame_count;
  u16 tile_count;
#if CUSTOM_CARTOON
  u16 frame_ms[3][4];
  u16 alarm_days_sprite, reserved;
#else
  RaceRect digits;
  RaceRect bubble;
#endif
} RaceLayout;

#if CUSTOM_CARTOON
#define SCENE_MAGIC "CART"
_Static_assert(sizeof(RaceLayout) == 40u, "CART v1 layout");
#else
#define SCENE_MAGIC "CHAS"
_Static_assert(sizeof(RaceLayout) == 28u, "CHAS v1 layout");
#endif

static RaceLayout layout;
static u8 active;
static u16 shown_frame = NO_FRAME;
static u16 shown_background;
static u32 sampled_ms;
static u16 sampled_total;
static u16 sampled_remaining;
static u16 fraction_ms;
static u8 was_running;

void RaceScene_Load(int skin_ready)
{
  active = 0;
  if (!skin_ready || UI_ReadLayout(0x600u, SCENE_MAGIC, &layout, sizeof(layout)) != 0) return;

  const u32 capacity = Flash_CapacityBytes();
  if (layout.frame_count < 2u || layout.frame_count > 257u || !layout.tile_count ||
      layout.maps < UI_SPR_OFF || layout.maps > capacity || (layout.maps & 1u) ||
      layout.frame_count * MAP_BYTES > capacity - layout.maps ||
      layout.tiles < layout.maps + layout.frame_count * MAP_BYTES || layout.tiles > capacity ||
      (u32)layout.tile_count * RACE_TILE_BYTES > capacity - layout.tiles
#if !CUSTOM_CARTOON
      ||
      layout.digits.x >= layout.digits.right || layout.digits.y >= layout.digits.bottom ||
      layout.bubble.x >= layout.bubble.right || layout.bubble.y >= layout.bubble.bottom ||
      layout.digits.right > 320u || layout.bubble.right > 320u || layout.bubble.bottom > 240u ||
      layout.digits.bottom + RACE_TILE_SIZE > layout.bubble.y
#endif
     )
  {
    printf("[UI] " SCENE_MAGIC " invalid partitions\r\n");
    return;
  }
#if CUSTOM_CARTOON
  if ((u32)layout.alarm_days_sprite + 6u > UI_SpriteCount() || layout.reserved) return;
  for (unsigned page = 0; page < 3u; ++page)
    for (unsigned state = 0; state < 4u; ++state)
      if (layout.frame_ms[page][state] < 20u || layout.frame_ms[page][state] > 2000u)
        return;
#endif
  shown_frame = NO_FRAME;
  active = 1;
  printf("[UI] " SCENE_MAGIC " flash (%u race frames)\r\n", (unsigned)layout.frame_count);
}

int RaceScene_Active(void) { return active; }

#if CUSTOM_CARTOON
u16 RaceScene_RobotInterval(unsigned page, unsigned state)
{
  return page < 3u && state < 4u ? layout.frame_ms[page][state] : UI_CANI_MS_PER_FRAME;
}

void RaceScene_DrawAlarmDays(unsigned days, int enabled)
{
  static u16 background;
  static u8 last = 0xFFu;
  if (!active || days < 5u || days > 7u) return;
  const u8 state = (u8)((days - 5u) * 2u + !!enabled);
  if (background == g_ui_bg_ver && last == state) return;
  background = g_ui_bg_ver;
  last = state;
  UI_DrawSpriteAuto(layout.alarm_days_sprite + state);
}
#endif

static u16 race_frame(u16 total, u16 remaining, int running, int finished, int idle, u32 now)
{
  const u16 final = layout.frame_count - 1u;
  if (idle || !total || remaining > total)
  {
    sampled_total = 0u;
    was_running = 0u;
    return 0u;
  }
  if (finished) return final;

  if (total != sampled_total || remaining != sampled_remaining)
  {
    sampled_total = total;
    sampled_remaining = remaining;
    sampled_ms = now;
    fraction_ms = 0u;
  }
  if (running)
  {
    if (!was_running) sampled_ms = now - fraction_ms;
    const u32 age = now - sampled_ms;
    fraction_ms = age < 1000u ? (u16)age : 999u;
  }
  was_running = !!running;
  const u32 elapsed = (u32)(total - remaining) * 1000u + fraction_ms;
  const u32 duration = (u32)total * 1000u;
  return elapsed >= duration ? final : (u16)(((u64)elapsed * final) / duration);
}

void RaceScene_Draw(u16 total, u16 remaining, int running, int finished, int idle, u32 now)
{
  if (!active) return;
  const u16 next = race_frame(total, remaining, running, finished, idle, now);
  const u16 previous = shown_background == g_ui_bg_ver ? shown_frame : NO_FRAME;
  if (next == previous) return;

  /* Only two rows of map IDs on the stack. The LCD layer reuses its pixel buffer. */
  u16 current[TILES_X], old[TILES_X];
  for (u16 y = 0; y < TILES_Y; ++y)
  {
    const u32 row = y * sizeof(current);
    const u16 top = y * RACE_TILE_SIZE;
#if CUSTOM_CARTOON
    /* The packer checks that the race tiles never cover the counter or robot. */
    const RaceRect skip = {0};
#else
    const RaceRect skip = top < layout.digits.bottom ? layout.digits : layout.bubble;
#endif
    Flash_Read(layout.maps + next * MAP_BYTES + row, (u8 *)current, sizeof(current));
    if (previous != NO_FRAME)
      Flash_Read(layout.maps + previous * MAP_BYTES + row, (u8 *)old, sizeof(old));
    else
      memset(old, 0, sizeof(old));   /* The ordinary countdown background was just uploaded. */
    for (u16 x = 0; x < TILES_X; ++x)
    {
      const u16 id = current[x];
      if (id == old[x] || id > layout.tile_count) continue;
      if (id == 0u) continue;         /* A grid position is either static in every frame or always has a tile. */
      UI_DrawRaceTile(layout.tiles + (u32)(id - 1u) * RACE_TILE_BYTES,
                       x * RACE_TILE_SIZE, top, skip);
    }
  }
  shown_frame = next;
  shown_background = g_ui_bg_ver;
}
#endif
