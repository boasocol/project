"""Pack the supplied sports art and the countdown boat into 2 MiB or 8 MiB Flash."""

import argparse
import os
from pathlib import Path
import struct
import tempfile
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageSequence

from build_seasons import (BG_BYTES, BG_OFF, CONFIG_OFF, FONT_OFF, SKIN_ROOT, SPR_OFF,
                           Sprites, compile_font, countdown_layout, glyph, read_background,
                           rgb565, ui_layout)


BLUE = "#124988"
GREEN = "#3E581D"
INK = "#253B53"
PAGES = ("时间", "倒计时", "闹钟")
BOAT_Y = 77
BOAT_START, BOAT_END = 46, 217


def cut_boat(proof):
    box = (138, BOAT_Y, 196, 142)
    boat = proof.crop(box).convert("RGBA")
    outline = (
        (165, 79), (168, 77), (171, 81), (177, 93), (189, 107), (195, 113),
        (193, 117), (188, 120), (184, 128), (176, 135), (168, 138), (154, 140),
        (142, 140), (138, 136), (139, 132), (143, 128), (143, 116), (139, 111),
        (138, 108), (144, 103), (149, 101), (152, 97), (154, 98), (153, 105),
        (158, 99),
    )
    scale = 4
    mask = Image.new("L", (boat.width * scale, boat.height * scale))
    ImageDraw.Draw(mask).polygon([((x - box[0]) * scale, (y - box[1]) * scale)
                                  for x, y in outline], fill=255)
    boat.putalpha(mask.resize(boat.size, Image.Resampling.LANCZOS))
    return boat


def clear_gif_canvas(frame):
    rgba = frame.convert("RGBA")
    if rgba.getextrema()[3][0] < 255:
        return rgba
    rgb = np.asarray(rgba, dtype=np.int16)[:, :, :3]
    distance = np.abs(rgb - rgb[0, 0]).max(axis=2)
    near_canvas = Image.fromarray(np.uint8(distance <= 10) * 255)
    padded = Image.new("L", (near_canvas.width + 2, near_canvas.height + 2), 255)
    padded.paste(near_canvas, (1, 1))
    ImageDraw.floodfill(padded, (0, 0), 128)
    rgba.putalpha(Image.fromarray(np.uint8(np.asarray(padded)[1:-1, 1:-1] != 128) * 255))
    return rgba


def mascot(sprites, source, page, placement=None):
    groups = {}
    timing = {}
    frames_by_state = {}
    for state, label in (("idle", "休眠"), ("wake", "唤醒"), ("ack", "接收指令")):
        with Image.open(source / f"{page}_{label}.gif") as gif:
            if not 1 <= gif.n_frames <= 16:
                raise ValueError(f"{page}/{label} must contain 1–16 frames")
            frames_by_state[state] = [clear_gif_canvas(frame) for frame in ImageSequence.Iterator(gif)]
            gif.seek(0)
            timing[state] = gif.info.get("duration", 250)
    bounds = [frame.getbbox() for frames in frames_by_state.values() for frame in frames]
    if any(bound is None for bound in bounds):
        raise ValueError(f"{page} has an empty mascot frame")
    crop = (min(b[0] for b in bounds), min(b[1] for b in bounds),
            max(b[2] for b in bounds), max(b[3] for b in bounds))
    x, y, width, height = placement or (*crop[:2], crop[2] - crop[0], crop[3] - crop[1])
    for state, frames in frames_by_state.items():
        groups[state] = {"first": len(sprites.entries), "count": len(frames)}
        for frame in frames:
            sprite = frame.crop(crop).resize((width, height), Image.Resampling.LANCZOS)
            sprites.add(sprite, x, y)
    groups["ring"] = groups["wake"]
    return groups, (timing["idle"], timing["wake"], timing["wake"], timing["ack"])


def digits(sprites, font, cell, color):
    face = ImageFont.truetype(font, cell[1] + 9)
    first = len(sprites.entries)
    for character in "0123456789:":
        width = 12 if character == ":" else cell[0]
        sprites.add(glyph(character, face, color, (width, cell[1])))
    return first, first + 10


def clock_row(group, x, y):
    return {"digits": group[0], "colon": group[1], "x": x, "y": y}


def field(box, color, font=0):
    return {"box": box, "font": font, "color": color, "centered": True}


def make_layout(sprites, args, main_proof, alarm_on, alarm_off):
    main_nums = digits(sprites, args.digits_font, (22, 34), GREEN)
    alarm_nums = digits(sprites, args.digits_font, (29, 49), INK)
    timer_nums = digits(sprites, args.digits_font, (27, 45), BLUE)
    slot = len(sprites.entries)
    face = ImageFont.truetype(args.digits_font, 22)
    for number in "123":
        sprites.add(glyph(number, face, "#674922", (17, 24)))

    status = {}
    for name, box in (("timer", (99, 1, 123, 31)), ("hourly", (124, 3, 155, 26)),
                      ("alarm", (164, 1, 191, 34))):
        status[name] = {"at": list(box[:2]), "sprite": sprites.add(main_proof.crop(box).convert("RGBA"))}

    weekdays = [None] * 4
    for box in ((32, 174, 116, 227), (122, 174, 204, 227), (209, 174, 300, 227)):
        weekdays.append({"at": list(box[:2]),
                         "on": sprites.add(alarm_on.crop(box).convert("RGBA")),
                         "off": sprites.add(alarm_off.crop(box).convert("RGBA"))})

    main_robot, main_ms = mascot(sprites, args.source, PAGES[0], (18, 37, 76, 60))
    timer_robot, timer_ms = mascot(sprites, args.source, PAGES[1], (13, 31, 73, 41))
    alarm_robot, alarm_ms = mascot(sprites, args.source, PAGES[2])
    main = {"numbers": clock_row(main_nums, [191, 214, 237, 249, 272], 37),
            "date": field([19, 178, 82, 16], "#493721"),
            "weekday": field([19, 194, 82, 16], "#493721"),
            "lunar": field([19, 210, 82, 16], "#493721"),
            "lunar_prefix": True,
            "temperature": field([139, 198, 53, 23], "#283A16", 2),
            "humidity": field([231, 198, 57, 23], "#283A16", 2),
            "robot": main_robot, "status_icons": status}
    timer = {"digits": {"y": 30, "short_x": [97, 127, 157, 171, 201],
                        "long_x": [87, 116, 145, 174, 188, 217],
                        "clear": [87, 30, 157, 45], "digits": timer_nums[0], "colon": timer_nums[1]},
             "title": {"center": 164, "y": 12, "font": 2, "color": BLUE, "rules": [None, None]},
             "progress": {"type": "hidden"},
             "buttons": {"centers": [75, 160, 245], "y": 222, "font": 0, "color": BLUE},
             "robot": timer_robot}
    alarm = {"numbers": clock_row(alarm_nums, [96, 127, 158, 171, 202], 48),
             "slot": {"sprites": slot, "at": [176, 145]},
             "weekdays": weekdays, "robot": alarm_robot}
    return {"version": 1, "main": main, "countdown": timer, "alarm": alarm}, (*main_ms, *timer_ms, *alarm_ms)


def pack(args):
    source = args.source
    backgrounds = [read_background(source, name) for name in
                   ("时间（抠图）", "倒计时（抠图）", "闹钟（抠图）")]
    sprites = Sprites()
    boat = cut_boat(read_background(source, "倒计时_进行中"))
    boat_id = sprites.add(boat, BOAT_START, BOAT_Y)
    profile, timing = make_layout(sprites, args, read_background(source, "时间"),
                                  read_background(source, "闹钟打开"), read_background(source, "闹钟关闭"))
    output = args.output or SKIN_ROOT / "out" / f"flash_sport_{args.flash_mib}m.bin"
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as temp:
        font = compile_font(Path(temp), args.text_font.resolve(), profile, extra_text="")
        spr, cntl, skin, icons = ui_layout.blocks(profile, sprites.pack(), font, source,
                                                  include_status_icons=True)

    boat_data = struct.pack("<16H", boat_id, BOAT_START, BOAT_END, BOAT_Y, *timing)
    boat_block = struct.pack("<4sHHI", b"BOAT", 1, len(boat_data), zlib.crc32(boat_data)) + boat_data
    header = struct.pack("<4s7I", b"HTUI", 1, BG_OFF, BG_BYTES * 3, FONT_OFF, CONFIG_OFF - FONT_OFF,
                         CONFIG_OFF, SPR_OFF - CONFIG_OFF)
    config = bytes((80, 8, 0, 7, 0, 1)) + bytes(10)
    conf = struct.pack("<4sIII", b"CONF", 1, len(config), zlib.crc32(config)) + config
    records = [(0, header + struct.pack("<I", zlib.crc32(header))),
               (countdown_layout.OFFSET, cntl), (ui_layout.OFFSET, skin),
               (ui_layout.STATUS_ICONS_OFFSET, icons), (0x600, boat_block),
               (FONT_OFF, font), (CONFIG_OFF, conf), (SPR_OFF, spr)]
    records.extend((BG_OFF + page * BG_BYTES, rgb565(art)) for page, art in enumerate(backgrounds))
    image = bytearray(b"\xff" * (args.flash_mib << 20))
    end = 0
    for start, data in sorted(records):
        if start < end or start + len(data) > len(image):
            raise ValueError(f"overlap or overflow at partition {start:#x}")
        end = start + len(data)
        image[start:end] = data
    with tempfile.NamedTemporaryFile(dir=output.parent, suffix=".tmp", delete=False) as temp:
        staged = Path(temp.name)
        try:
            temp.write(image)
            temp.close()
            os.replace(staged, output)
        finally:
            staged.unlink(missing_ok=True)
    print(f"{output}: {len(image):,} bytes, {len(sprites.entries)} sprites, end {end:#x}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--flash-mib", type=int, choices=(2, 8), default=8)
    parser.add_argument("--text-font", type=Path, default=SKIN_ROOT / "assets/fonts/SourceHanSansSC-Medium.otf")
    parser.add_argument("--digits-font", type=Path, default=SKIN_ROOT / "assets/fonts/SourceHanSansSC-Bold.otf")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    try:
        pack(args)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
