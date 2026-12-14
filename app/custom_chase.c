#include "custom_chase.h"

#if CUSTOM_CHASE
#include "flash_read.h"
#include "ui.h"
#include <stdio.h>
#include <string.h>

#define TILES_X (320u / CHASE_TILE_SIZE)
#define TILES_Y (240u / CHASE_TILE_SIZE)
#define MAP_BYTES (TILES_X * TILES_Y * sizeof(u16))
#define NO_FRAME 0xFFFFu

/* CHAS v1. Each frame maps the grid to deduplicated RGB565 tiles. */
typedef struct {
  u32 maps;
  u32 tiles;
  u16 frame_count;
  u16 tile_count;
  ChaseRect digits;
  ChaseRect bubble;
} ChaseLayout;

_Static_assert(sizeof(ChaseLayout) == 28u, "CHAS v1 layout");
static ChaseLayout layout;
static u8 active;
static u16 shown_frame = NO_FRAME;
static u16 shown_background;
static u32 sampled_ms;
static u16 sampled_total;
static u16 sampled_remaining;
static u16 fraction_ms;
static u8 was_running;

void Chase_Load(int skin_ready)
{
  active = 0;
  if (!skin_ready || UI_ReadLayout(0x600u, "CHAS", &layout, sizeof(layout)) != 0) return;

  const u32 capacity = Flash_CapacityBytes();
  if (layout.frame_count < 2u || layout.frame_count > 257u || !layout.tile_count ||
      layout.maps < UI_SPR_OFF || layout.maps > capacity || (layout.maps & 1u) ||
      layout.frame_count * MAP_BYTES > capacity - layout.maps ||
      layout.tiles < layout.maps + layout.frame_count * MAP_BYTES || layout.tiles > capacity ||
      (u32)layout.tile_count * CHASE_TILE_BYTES > capacity - layout.tiles ||
      layout.digits.x >= layout.digits.right || layout.digits.y >= layout.digits.bottom ||
      layout.bubble.x >= layout.bubble.right || layout.bubble.y >= layout.bubble.bottom ||
      layout.digits.right > 320u || layout.bubble.right > 320u || layout.bubble.bottom > 240u ||
      layout.digits.bottom + CHASE_TILE_SIZE > layout.bubble.y)
  {
    printf("[UI] CHAS invalid partitions\r\n");
    return;
  }
  shown_frame = NO_FRAME;
  active = 1;
  printf("[UI] CHAS flash (%u chase frames)\r\n", (unsigned)layout.frame_count);
}

int Chase_Active(void) { return active; }

static u16 chase_frame(u16 total, u16 remaining, int running, int finished, int idle, u32 now)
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

void Chase_Draw(u16 total, u16 remaining, int running, int finished, int idle, u32 now)
{
  if (!active) return;
  const u16 next = chase_frame(total, remaining, running, finished, idle, now);
  const u16 previous = shown_background == g_ui_bg_ver ? shown_frame : NO_FRAME;
  if (next == previous) return;

  /* Only two rows of map IDs on the stack. The LCD layer reuses its pixel buffer. */
  u16 current[TILES_X], old[TILES_X];
  for (u16 y = 0; y < TILES_Y; ++y)
  {
    const u32 row = y * sizeof(current);
    const u16 top = y * CHASE_TILE_SIZE;
    const ChaseRect skip = top < layout.digits.bottom ? layout.digits : layout.bubble;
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
      UI_DrawChaseTile(layout.tiles + (u32)(id - 1u) * CHASE_TILE_BYTES,
                       x * CHASE_TILE_SIZE, top, skip);
    }
  }
  shown_frame = next;
  shown_background = g_ui_bg_ver;
}
#endif
