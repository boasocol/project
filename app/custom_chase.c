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
#define RUNNER_BYTES (CHASE_RUNNER_WIDTH * CHASE_RUNNER_HEIGHT * 2u)
#define RACE_POINTS 481u
#define LOOP_POINTS 720u
#define LAP_SECONDS 120u
#define RUNNER_GAP (LOOP_POINTS / 10u)

/* CHAS v1. Each frame maps the grid to deduplicated RGB565 tiles. */
typedef struct {
  u32 maps;
  u32 tiles;
  u16 frame_count;
  u16 tile_count;
  ChaseRect digits;
  ChaseRect bubble;
} ChaseLayout;

/* RUNR v1 adds independent runner poses and positions to the CHAS tile bank. */
typedef struct {
  u32 poses, race, loop;
  u16 pose_count, pose_ms;
} RunnerLayout;

typedef struct {
  u16 x;
  u8 y, mirror;
} RunnerPoint;

_Static_assert(sizeof(ChaseLayout) == 28u, "CHAS v1 layout");
_Static_assert(sizeof(RunnerLayout) == 16u && sizeof(RunnerPoint) == 4u, "RUNR v1 layout");
static ChaseLayout layout;
static RunnerLayout runners;
static u8 active;
static u8 animated;
static u16 shown_frame = NO_FRAME;
static u16 shown_background;
static ChasePose shown_poses[2];
static u32 sampled_ms;
static u16 sampled_total;
static u16 sampled_remaining;
static u16 fraction_ms;
static u8 was_running;
static u32 up_second, up_sampled_ms;
static u16 up_fraction_ms;
static u8 up_was_running;

static int load_runners(u32 capacity)
{
  if (UI_ReadLayout(0x640u, "RUNR", &runners, sizeof(runners)) != 0) return 0;
  const u32 tile_end = layout.tiles + (u32)layout.tile_count * CHASE_TILE_BYTES;
  if (runners.pose_count < 2u || runners.pose_count > 32u ||
      runners.pose_ms < 20u || runners.pose_ms > 1000u ||
      runners.poses < tile_end || runners.poses > capacity ||
      runners.pose_count * (2u * RUNNER_BYTES) > capacity - runners.poses ||
      runners.race != runners.poses + runners.pose_count * (2u * RUNNER_BYTES) ||
      RACE_POINTS * (2u * sizeof(RunnerPoint)) > capacity - runners.race ||
      runners.loop != runners.race + RACE_POINTS * (2u * sizeof(RunnerPoint)) ||
      LOOP_POINTS * sizeof(RunnerPoint) > capacity - runners.loop)
    return 0;
  return 1;
}

void Chase_Load(int skin_ready)
{
  active = 0;
  animated = 0;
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
  memset(shown_poses, 0, sizeof(shown_poses));
  animated = load_runners(capacity);
  active = 1;
  printf("[UI] CHAS flash (%u chase frames, %u runner poses)\r\n", (unsigned)layout.frame_count,
         animated ? (unsigned)runners.pose_count : 0u);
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

static ChasePose read_pose(u32 address, unsigned animal, u32 elapsed)
{
  RunnerPoint point;
  Flash_Read(address, (u8 *)&point, sizeof(point));
  if (point.x >= 320u || point.y >= 240u || point.mirror > 1u) return (ChasePose){0};
  const u32 gait = (elapsed / runners.pose_ms) % runners.pose_count;
  return (ChasePose){runners.poses + (animal * runners.pose_count + gait) * RUNNER_BYTES,
                     (s16)((int)point.x - (int)CHASE_RUNNER_WIDTH / 2),
                     (s16)((int)point.y - (int)CHASE_RUNNER_HEIGHT * 2 / 3), point.mirror};
}

static int same_pose(ChasePose a, ChasePose b)
{
  return a.pixels == b.pixels && a.x == b.x && a.y == b.y && a.mirror == b.mirror;
}

static int touches_tile(ChasePose pose, int x, int y)
{
  return pose.pixels && pose.x < x + (int)CHASE_TILE_SIZE && pose.y < y + (int)CHASE_TILE_SIZE &&
         pose.x + (int)CHASE_RUNNER_WIDTH > x && pose.y + (int)CHASE_RUNNER_HEIGHT > y;
}

static void draw_race(u16 next, const ChasePose poses[2])
{
  const int new_background = shown_frame == NO_FRAME || shown_background != g_ui_bg_ver;
  /* In RUNR skins frame 0 is the clean background already uploaded by UI_SetScreen. */
  const u16 previous = new_background ? (animated ? 0u : NO_FRAME) : shown_frame;
  const int changed = new_background || !same_pose(poses[0], shown_poses[0]) ||
                      !same_pose(poses[1], shown_poses[1]);
  if (next == previous && !changed) return;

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
      if (id == 0u || id > layout.tile_count) continue;
      if (id == old[x] && (!changed ||
          !(touches_tile(poses[0], x * CHASE_TILE_SIZE, top) ||
            touches_tile(poses[1], x * CHASE_TILE_SIZE, top) ||
            touches_tile(shown_poses[0], x * CHASE_TILE_SIZE, top) ||
            touches_tile(shown_poses[1], x * CHASE_TILE_SIZE, top)))) continue;
      UI_DrawChaseTile(layout.tiles + (u32)(id - 1u) * CHASE_TILE_BYTES,
                       x * CHASE_TILE_SIZE, top, skip, poses);
    }
  }
  shown_frame = next;
  shown_background = g_ui_bg_ver;
  memcpy(shown_poses, poses, sizeof(shown_poses));
}

void Chase_Draw(u16 total, u16 remaining, int running, int finished, int idle, u32 now)
{
  if (!active) return;
  up_second = 0;
  up_fraction_ms = 0;
  up_was_running = 0;
  const u16 next = chase_frame(total, remaining, running, finished, idle, now);
  ChasePose poses[2] = {{0}};
  if (animated)
  {
    const u32 duration = (u32)total * 1000u;
    const u32 elapsed = idle || remaining > total || !duration ? 0u :
                        (u32)(total - remaining) * 1000u + fraction_ms;
    const u32 point = !duration || idle ? 0u :
                      finished || elapsed >= duration ? RACE_POINTS - 1u :
                      (u32)(((u64)elapsed * (RACE_POINTS - 1u)) / duration);
    const u32 gait_ms = finished ? 0u : elapsed;
    const u32 pair = runners.race + point * (2u * sizeof(RunnerPoint));
    poses[0] = read_pose(pair, 0, gait_ms);
    poses[1] = read_pose(pair + sizeof(RunnerPoint), 1, gait_ms);
  }
  draw_race(next, poses);
}

void Chase_DrawCountUp(u32 seconds, int running, int idle, u32 now)
{
  if (!active) return;
  if (!animated)
  {
    Chase_Draw(0, 0, 0, 0, 1, now);
    return;
  }
  sampled_total = 0;
  was_running = 0;
  if (idle || seconds != up_second)
  {
    up_second = seconds;
    up_sampled_ms = now;
    up_fraction_ms = 0;
  }
  if (running)
  {
    if (!up_was_running) up_sampled_ms = now - up_fraction_ms;
    const u32 age = now - up_sampled_ms;
    up_fraction_ms = age < 1000u ? (u16)age : 999u;
  }
  up_was_running = !!running;

  const u32 elapsed = (seconds % LAP_SECONDS) * 1000u + up_fraction_ms;
  const u32 offset = elapsed * LOOP_POINTS / (LAP_SECONDS * 1000u);
  const u32 sheep = (offset + RUNNER_GAP / 2u) % LOOP_POINTS;
  const u32 wolf = (offset + LOOP_POINTS - RUNNER_GAP / 2u) % LOOP_POINTS;
  /* Use total elapsed time for the gait, including across lap boundaries. */
  const u32 gait_period = runners.pose_count * runners.pose_ms;
  const u32 gait_ms = ((seconds % gait_period) * 1000u + up_fraction_ms) % gait_period;
  const ChasePose poses[] = {
    read_pose(runners.loop + sheep * sizeof(RunnerPoint), 0, gait_ms),
    read_pose(runners.loop + wolf * sizeof(RunnerPoint), 1, gait_ms),
  };
  draw_race(0, poses);
}
#endif
