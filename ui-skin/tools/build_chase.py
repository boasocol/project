"""Pack the Sheep/Wolf custom UI from the supplied 320×240 art."""

import argparse
import os
from pathlib import Path
import struct
import tempfile
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageSequence

from build_seasons import (BG_OFF, BG_BYTES, FONT_OFF, CONFIG_OFF, SPR_OFF, SKIN_ROOT,
                           Sprites, animation, bubble, compile_font, glyph,
                           read_background, rgb565, row, text, ui_layout, countdown_layout)

TILE = 16
FRAME_COUNT = 241
SHEEP_START = 0.055
SHEEP_FINISH = 1.036
WOLF_START = -0.055
WOLF_CRUISE = 0.990
WOLF_SPRINT_START = 0.85
WOLF_FINISH = 0.985
TIMER_BOX = (96, 102, 224, 138)
BUBBLE_BOX = (62, 197, 135, 227)
COLORS = ("#F66758", "#FFAA2C", "#59CEF0", "#9B68EF", "#75CD3F")
RUNNER_GIF = "sheep_wolf_ref1_layout_320x240.gif"
RUNNER_BOXES = ((46,56,98,100), (151,50,203,94))
RUNNER_KEY = 0xF81F
RACE_POINTS = 481
LOOP_POINTS = 720

# Traced on the clean timer art. The flag and its placard stay in color.
TRACK_OUTSIDE = [(20,120),(24,106),(33,95),(45,85),(57,78),(72,71),(97,64),
                 (126,60),(161,61),(194,61),(220,63),(248,71),(272,83),(287,99),
                 (296,116),(299,130),(296,146),(286,158),(276,167),(247,180),
                 (210,186),(178,189),(141,189),(102,185),(70,176),(46,163),
                 (29,147),(21,134)]
TRACK_INSIDE = [(61,123),(68,110),(86,99),(108,92),(132,88),(161,88),(191,89),
                (215,92),(235,100),(249,112),(254,126),(249,137),(234,144),
                (209,151),(181,154),(146,154),(116,152),(92,146),(73,139),(63,131)]
# The label face is colored decoration. The checker borders and surrounding lane can be grayed.
FLAG = [(135,63),(171,63),(167,85),(130,85)]


def cutout(image, bounds, outline):
    patch = np.array(image.crop(bounds).convert("RGBA"))
    height, width = patch.shape[:2]
    oversample = 4
    mask = Image.new("L", (width * oversample, height * oversample))
    ImageDraw.Draw(mask).polygon(
        [(round(x * oversample), round(y * oversample)) for x, y in outline], fill=255)
    alpha = np.asarray(mask.resize((width, height), Image.Resampling.BOX))
    opaque = np.argwhere(alpha == 255)
    # The proof is flattened. Use the nearest solid ink at fractional edge
    # pixels so the old pink track and green grass don't transfer to the sprite.
    for y, x in np.argwhere((alpha > 0) & (alpha < 255)):
        offset = opaque - (y, x)
        iy, ix = opaque[np.argmin(np.sum(offset * offset, axis=1))]
        patch[y, x, :3] = patch[iy, ix, :3]
    patch[:, :, 3] = alpha
    sprite = Image.fromarray(patch)
    return sprite.crop(sprite.getbbox())


def runners(midrace):
    sheep_right = cutout(midrace, (236,111,291,162), [
        (23.5,15.5),(25.6,14),(28.5,11.8),(32,10.7),(36.3,10.2),(40,10.9),
        (42.8,12.6),(44.7,15.1),(45,16.4),(47.6,16.8),(48.8,18.1),(48.9,20),
        (48.2,21.2),(48.8,23.8),(48.4,26.6),(47.3,28.3),(46.2,29.4),(45.8,31.1),
        (46.8,32.7),(48.4,33.2),(50,34.7),(49.8,36.2),(48.1,37.1),(45.6,37.4),
        (44,37.6),(44,39.1),(44.7,40.2),(43.8,41.9),(42.1,42.4),(40.7,41.9),
        (39.6,40.4),(39,40.1),(32,40.6),(26,40.7),(23,40.5),(21.3,41),
        (20.8,43.2),(19.8,43.6),(18.2,43.5),(17.4,42.3),(17.2,40.5),
        (15.5,41),(13.4,40.7),(12.2,40),(11.9,38.1),(12.4,36.4),(13.5,35.4),
        (13.6,32.4),(12.1,32),(11,31.1),(10.5,29.4),(11.4,27.5),(13.4,26.3),
        (15.6,25.6),(17.4,24.5),(19.1,23.6),(21.7,23.2),(22.4,20.5),(23.2,18.1),
    ])
    wolf_right = cutout(midrace, (175,139,232,187), [
        (23.5,11.8),(23.7,9.4),(24.8,8.2),(26.5,8.1),(28.3,9.2),(29.5,10.4),
        (31,10.1),(33.4,9.8),(34.2,7.8),(35,6.1),(36.3,5.9),(37.7,7.2),
        (38.6,9.4),(39.3,11.1),(41,12.5),(41.8,14.5),(42.9,15.8),(44.1,17.6),
        (45.9,18.6),(47,19.2),(47,21),(46.4,22.2),(45.7,24.2),(44.4,25.9),
        (42.8,27.3),(40.5,28.5),(38.7,29.3),(39.4,30.5),(40.7,31.1),(42.1,32.4),
        (42.9,33.9),(42.2,35.1),(40.4,36),(38.2,35.7),(36.2,35.4),(36.6,36.6),
        (37.1,37.8),(36.1,39.3),(34.7,39.7),(32.7,39.2),(30.6,38.3),(29.2,37.3),
        (27.4,36.7),(24.4,36.9),(22.2,36.3),(20.2,35.5),(19.2,36.5),(17.8,37.6),
        (16.5,37.9),(15,37.3),(14,36.2),(12.7,36),(11.1,35.6),(9.4,36.4),
        (7.6,36.9),(6.6,36.5),(5.7,35.4),(6.2,34),(6.6,32.5),(7.4,31.5),
        (6.1,30.7),(4.7,29.8),(3.6,28.4),(3.4,26.8),(4.1,25.2),(5.2,23.7),
        (7,22.9),(10.3,22.3),(13.5,22.7),(14.7,21.7),(15.9,19.7),(16.8,17.2),
        (17.7,15.4),(19.1,14.5),(21.3,14.2),(23.4,14.6),
    ])
    return tuple((sprite.transpose(Image.Transpose.FLIP_LEFT_RIGHT), sprite)
                 for sprite in (sheep_right, wolf_right))


def track_maps():
    area = Image.new("L", (320, 240))
    draw = ImageDraw.Draw(area)
    draw.polygon(TRACK_OUTSIDE, fill=255)
    draw.polygon(TRACK_INSIDE, fill=0)
    draw.polygon(FLAG, fill=0)
    yy, xx = np.indices((240, 320))
    phase = np.arctan2((160 - xx) / 120, (123 - yy) / 48) / (2 * np.pi)
    return np.asarray(area) != 0, np.mod(phase, 1.0)


def runner_positions(fraction):
    sheep = SHEEP_START + (SHEEP_FINISH - SHEEP_START) * fraction
    wolf = WOLF_START + WOLF_CRUISE * fraction
    sprint = max(0., (fraction - WOLF_SPRINT_START) / (1. - WOLF_SPRINT_START))
    return sheep, wolf + (WOLF_FINISH - WOLF_START - WOLF_CRUISE) * sprint ** 2


def runner_point(phase):
    angle = phase * 2 * np.pi
    return (round(160 - 120 * np.sin(angle)), round(123 - 48 * np.cos(angle)),
            int(np.cos(angle) < 0))


def runner_paths():
    race = b"".join(struct.pack("<HBB", *runner_point(phase))
                    for index in range(RACE_POINTS)
                    for phase in runner_positions(index / (RACE_POINTS - 1)))
    angles = np.linspace(0, 2 * np.pi, LOOP_POINTS * 10 + 1)
    lengths = np.r_[0.0, np.cumsum(np.hypot(np.diff(120 * np.sin(angles)),
                                            np.diff(48 * np.cos(angles))))]
    phases = np.interp(np.arange(LOOP_POINTS) * lengths[-1] / LOOP_POINTS,
                       lengths, angles) / (2 * np.pi)
    loop = b"".join(struct.pack("<HBB", *runner_point(phase)) for phase in phases)
    return race, loop


def runner_frames(path, preview_path=None):
    poses = [[], []]
    with Image.open(path) as gif:
        if gif.size != (320, 240):
            raise ValueError("runner GIF must be 320x240")
        durations = []
        for frame in ImageSequence.Iterator(gif):
            durations.append(frame.info.get("duration", 0))
            image = frame.convert("RGB")
            matte = np.array(image.getpixel((0, 0)), dtype=np.int16)
            for track, bounds in zip(poses, RUNNER_BOXES):
                crop = image.crop(bounds)
                distance = np.max(np.abs(np.asarray(crop, dtype=np.int16) - matte), axis=2)
                # floodfill edits pixels in place. Pillow shares a read-only
                # buffer with NumPy unless the image is copied first.
                alpha = Image.fromarray(np.uint8(distance > 12) * 255).copy()
                ImageDraw.floodfill(alpha, (0, 0), 128)
                alpha = alpha.point(lambda value: 0 if value == 128 else 255)
                if alpha.getpixel((0, 0)) != 0 or alpha.getbbox() is None:
                    raise ValueError("runner crop needs visible ink and a transparent margin")
                crop.putalpha(alpha)
                track.append(crop)
    if not 2 <= len(durations) <= 32 or len(set(durations)) != 1 or not 20 <= durations[0] <= 1000:
        raise ValueError("runner GIF needs 2–32 frames with the same frame duration")
    if preview_path:
        sheet = Image.new("RGB", (52 * len(durations), 88), "#B9DE96")
        for row_index, track in enumerate(poses):
            for index, sprite in enumerate(track):
                sheet.paste(sprite, (index * 52, row_index * 44), sprite)
        sheet.save(preview_path.with_name(preview_path.stem + "_runners.png"))
    packed = bytearray()
    for track in poses:
        for sprite in track:
            pixels = np.frombuffer(rgb565(sprite.convert("RGB")), dtype="<u2").reshape(44, 52)[::-1].copy()
            mask = np.asarray(sprite)[..., 3] != 0
            if np.any(pixels[mask] == RUNNER_KEY):
                raise ValueError("runner sprite contains its RGB565 transparency key")
            pixels[~mask] = RUNNER_KEY
            # The runner compositor consumes the same bottom-to-top columns as a tile.
            packed.extend(lcd_tile(pixels))
    return bytes(packed), len(durations), durations[0]


def chase_picture(base, gray, track, lap_phase, actors, fraction, index):
    sheep_at, wolf_at = runner_positions(fraction)
    # The staging sector runs from the wolf's initial position to the line.
    # Keep it colored until the final frame closes the lap.
    if fraction >= 1.0:
        shaded = track
    else:
        staging_start = 1.0 + WOLF_START
        shaded = track & (lap_phase <= wolf_at) & (lap_phase < staging_start)
    image = Image.fromarray(np.where(shaded[..., None], gray, base).astype(np.uint8)).convert("RGBA")
    if actors is None:
        return image.convert("RGB")
    positions = ((sheep_at, actors[0]), (wolf_at, actors[1]))
    drawn = []
    for position, poses in positions:
        angle = position * 2 * np.pi
        x = round(160 - 120 * np.sin(angle))
        y = round(123 - 48 * np.cos(angle))
        right = int(np.cos(angle) < 0)
        sprite = poses[right]
        moving = 0 < index < FRAME_COUNT - 1
        bob = (index % 4 in (1, 2)) if moving else 0
        drawn.append((y, sprite, (x - sprite.width // 2, y - sprite.height * 2 // 3 - bob)))
    for _, sprite, at in sorted(drawn, key=lambda entry: entry[0]):
        image.alpha_composite(sprite, at)
    return image.convert("RGB")


def lcd_tile(pixels):
    # ST7789 landscape mapping: controller column = 239 - y, controller row = x.
    return pixels[::-1, :].T.astype(">u2").tobytes()


def race_tiles(clean, actors, preview_path=None, frame_count=FRAME_COUNT):
    base = np.asarray(clean)
    gray = (base.astype(np.uint32) @ np.array([77, 150, 29], dtype=np.uint32) >> 8)[..., None]
    track, lap_phase = track_maps()
    frames = [chase_picture(base, gray, track, lap_phase, actors, i / (frame_count-1),
                            round(i * (FRAME_COUNT-1) / (frame_count-1))) for i in range(frame_count)]
    base_pixels = np.frombuffer(rgb565(clean), dtype="<u2").reshape(240, 320)[::-1]
    packed = np.stack([np.frombuffer(rgb565(frame), dtype="<u2").reshape(240, 320)[::-1] for frame in frames])
    changed = np.any(packed != base_pixels, axis=0)
    if preview_path:
        indices = tuple(round((frame_count - 1) * fraction) for fraction in (0., .08, .75, .95, 1.))
        preview = Image.new("RGB", (len(indices) * 320, 240))
        for col, index in enumerate(indices):
            preview.paste(frames[index], (col * 320, 0))
        preview.save(preview_path)
    maps = np.zeros((frame_count, 15, 20), dtype="<u2")
    tiles = {}
    for y in range(0, 240, TILE):
        for x in range(0, 320, TILE):
            patch = np.s_[y:y+TILE, x:x+TILE]
            if actors is not None and not changed[patch].any():
                continue
            for i, frame in enumerate(packed):
                data = lcd_tile(frame[patch])
                maps[i, y // TILE, x // TILE] = tiles.setdefault(data, len(tiles) + 1)
    return maps.tobytes(), b"".join(tiles), len(tiles)


def candy_digits(sprites, font_path, cell, colors=COLORS):
    face = ImageFont.truetype(font_path, cell[1] + 5)
    first = len(sprites.entries)
    for value in "0123456789:":
        width, height = (12, cell[1]) if value == ":" else cell
        left, top, right, bottom = face.getbbox(value)
        ink = Image.new("L", (right-left, bottom-top))
        ImageDraw.Draw(ink).text((-left, -top), value, font=face, fill=255)
        ink.thumbnail((width-5, height-5), Image.Resampling.LANCZOS)
        mask = Image.new("L", (width, height))
        px, py = (width-ink.width)//2, (height-ink.height)//2
        mask.paste(ink, (px, py))
        sprite = Image.new("RGBA", (width,height))
        halo = Image.new("RGBA", (width,height), "white")
        for ox, oy in ((-2,0),(2,0),(0,-2),(0,2),(-1,-1),(-1,1),(1,-1),(1,1)):
            sprite.paste(halo, (ox,oy), mask)
        fill = Image.new("RGBA", (width,height), colors[int(value) % len(colors)] if value != ":" else "#37B7F6")
        sprite.paste(fill, (0,0), mask)
        sprites.add(sprite)
    return first, first + 10


def layout(sprites, args, home, alarm_on, alarm_off, v3):
    main_digits = candy_digits(sprites, args.digits_font, (34, 49) if v3 else (32, 44))
    alarm_digits = candy_digits(sprites, args.digits_font, (37, 52))
    timer_digits = candy_digits(sprites, args.digits_font, (24, 36))
    tags = len(sprites.entries)
    for i in range(1, 4):
        sprites.add(glyph(str(i), ImageFont.truetype(args.digits_font, 15), "#693818", (14,15)))

    statuses = {}
    for name, box in (("timer", (9,0,33,25)), ("hourly", (34,0,64,25)), ("alarm", (66,0,96,25))):
        statuses[name] = {"at": list(box[:2]), "sprite": sprites.add(home.crop(box).convert("RGBA"))}

    def make_toggle(box):
        return {"at": list(box[:2]), "on": sprites.add(alarm_on.crop(box).convert("RGBA")),
                "off": sprites.add(alarm_off.crop(box).convert("RGBA"))}

    main = {"numbers": row([88, 119, 151, 164, 196], 133, main_digits),
            "date": text([52, 204, 73, 19], 0), "date_separator": ".",
            "weekday": text([131, 204, 58, 19], 0), "lunar": text([194, 204, 104, 19], 0),
            "lunar_prefix": True, "temperature": text([270, 97, 44, 17], 0),
            "humidity": text([277, 139, 36, 17], 0), "status_icons": statuses,
            "robot": animation(sprites, args.source, "时间", indexed=True,
                               placement=(24, 57, 62, 51) if v3 else (15, 68, 70, 58),
                               original_frames=v3)}
    if v3:
        main.update({"numbers": row([88, 122, 156, 168, 202], 130, main_digits),
                     "date": text([56, 206, 80, 17], 1),
                     "weekday": text([139, 206, 50, 17], 1),
                     "lunar": text([192, 206, 102, 17], 1),
                     "temperature": text([268, 97, 48, 18], 1),
                     "humidity": text([276, 138, 42, 18], 1)})
    timer = {"digits": {"y": 102, "short_x": [104, 131, 155, 168, 195],
                         "long_x": [96, 119, 142, 165, 177, 200],
                         "clear": [96,102,128,36], "digits": timer_digits[0], "colon": timer_digits[1]},
             "title": {"center": 160, "y": 13, "font": 0, "color": "#693818", "rules": [None, None]},
             "progress": {"type": "hidden"},
             "buttons": {"centers": [82,160,238], "y": 154, "font": 0, "color": "#693818"},
             "bubble": dict(bubble([62,197,73], "小羊快跑！\n灰狼来啦！", 0), line_height=15)}
    alarm = {"numbers": row([75, 111, 148, 163, 200], 35, alarm_digits),
             "slot": {"sprites": tags, "at": [46,64]},
             "switch": make_toggle((5,29,63,64)),
             "weekdays": [None]*4 + [make_toggle(box) for box in
                         ((15,98,102,148),(113,98,200,148),(207,98,306,148))],
             "bubble": dict(bubble([159,165,72], "主人，\n设置闹钟？", 0), line_height=15),
             "robot": animation(sprites, args.source, "闹钟", indexed=True)}
    return {"version": 1, "main": main, "countdown": timer, "alarm": alarm}


def container(magic, payload):
    return struct.pack("<4sHHI", magic, 1, len(payload), zlib.crc32(payload)) + payload


def pack(args):
    source = args.source
    timer = read_background(source, "倒计时_初始状态（抠图）")
    home = read_background(source, "时间")
    v3 = (source / "时间（抠图）.png").is_file()
    main = read_background(source, "时间（抠图）" if v3 else "时间（抠图)")
    alarm = read_background(source, "牧场闹钟空白框架_仅保留闹钟文字_320x240")
    sprites = Sprites()
    profile = layout(sprites, args, home, read_background(source, "闹钟_打开"),
                     read_background(source, "闹钟_关闭"), v3)

    runner_gif = source / RUNNER_GIF
    animated = runner_gif.is_file()
    version = "_v4" if animated else "_v3" if v3 else ""
    output = args.output or SKIN_ROOT / "out" / f"flash_chase{version}_{args.flash_mib}m.bin"
    output.parent.mkdir(parents=True, exist_ok=True)
    frame_count = FRAME_COUNT if args.flash_mib == 8 else 37
    actors = None if animated else runners(read_background(source, "倒计时_进行中"))
    maps, tiles, count = race_tiles(timer, actors, args.preview, frame_count)
    with tempfile.TemporaryDirectory(dir=output.parent) as directory:
        font = compile_font(Path(directory), args.text_font.resolve(), profile, extra_text="")
        spr, cntl, skin, sico = ui_layout.blocks(profile, sprites.pack(), font, source, include_status_icons=True)
    maps_off = (SPR_OFF + len(spr) + 255) & ~255
    tiles_off = (maps_off + len(maps) + 511) & ~511
    chase = container(b"CHAS", struct.pack("<2I10H", maps_off, tiles_off, frame_count, count,
                                            *TIMER_BOX, *BUBBLE_BOX))
    header = struct.pack("<4s7I", b"HTUI", 1, BG_OFF, BG_BYTES*3,
                         FONT_OFF, CONFIG_OFF-FONT_OFF, CONFIG_OFF, SPR_OFF-CONFIG_OFF)
    conf = bytes((80,8,0,7,0,1)) + bytes(10)
    config = struct.pack("<4sIII", b"CONF", 1, len(conf), zlib.crc32(conf)) + conf
    regions = [(0, header + struct.pack("<I", zlib.crc32(header))),
               (countdown_layout.OFFSET, cntl), (ui_layout.OFFSET, skin),
               (ui_layout.STATUS_ICONS_OFFSET, sico), (0x600, chase),
               (FONT_OFF, font), (CONFIG_OFF, config), (SPR_OFF, spr), (maps_off, maps), (tiles_off, tiles)]
    if animated:
        poses, pose_count, pose_ms = runner_frames(runner_gif, args.preview)
        race, loop = runner_paths()
        poses_off = tiles_off + len(tiles)
        race_off = poses_off + len(poses)
        loop_off = race_off + len(race)
        run = container(b"RUNR", struct.pack("<IIIHH", poses_off, race_off, loop_off, pose_count, pose_ms))
        regions.extend(((0x640, run), (poses_off, poses), (race_off, race), (loop_off, loop)))
    regions.extend((BG_OFF + page*BG_BYTES, rgb565(bg)) for page, bg in enumerate((main,timer,alarm)))
    image = bytearray(b"\xff" * (args.flash_mib << 20))
    end = 0
    for start, data in sorted(regions):
        if start < end or start + len(data) > len(image):
            raise ValueError(f"partition at {start:#x} needs {start+len(data):#x} bytes of Flash")
        end = start + len(data)
        image[start:end] = data
    with tempfile.NamedTemporaryFile(dir=output.parent, suffix=".tmp", delete=False) as handle:
        staged = Path(handle.name)
        try:
            handle.write(image)
            handle.close()
            os.replace(staged, output)
        finally:
            staged.unlink(missing_ok=True)
    print(f"{output}: {len(image):,} bytes ({frame_count} chase frames, {count} tiles, end {end:#x})")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--text-font", type=Path, default=SKIN_ROOT/"assets/fonts/LXGWWenKai-Medium.ttf")
    parser.add_argument("--digits-font", type=Path, default=SKIN_ROOT/"assets/fonts/SourceHanSansSC-Bold.otf")
    parser.add_argument("--flash-mib", type=int, choices=(2,8), default=8)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--preview", type=Path)
    pack(parser.parse_args())
