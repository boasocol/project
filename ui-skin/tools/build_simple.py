"""Pack the minimalist 320×240 skin and its countdown progress artwork."""

import argparse
import os
from pathlib import Path
from statistics import median
import struct
import tempfile
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont, ImageSequence

from build_chase import container, cutout
from build_seasons import (
    BG_BYTES, BG_OFF, CONFIG_OFF, FONT_OFF, SKIN_ROOT, SPR_OFF, Sprites, compile_font,
    countdown_layout, digits, glyph, read_background, rgb565, row, transparent_frame, ui_layout,
)


BAR_BOX = (80, 118, 236, 141)
ALARM_FACE = (20, 38, 198, 97)
DARK = "#4b4b4b"
WHITE = "#ffffff"


def indexed_rgb(image, colors):
    rgba = image.convert("RGBA")
    indexed = rgba.convert("RGB").quantize(colors=colors, dither=Image.Dither.NONE)
    result = indexed.convert("RGBA")
    result.putalpha(rgba.getchannel("A"))
    return result


def add_robot(sprites, source, page, placement):
    frames, intervals = {}, {}
    for state, label in (("idle", "休眠"), ("wake", "唤醒"), ("ack", "接收指令")):
        with Image.open(source / f"{page}_{label}.gif") as gif:
            intervals[state] = round(median(f.info.get("duration", 250)
                                            for f in ImageSequence.Iterator(gif)))
            frames[state] = [transparent_frame(f) for f in ImageSequence.Iterator(gif)]
    bounds = [frame.getbbox() for group in frames.values() for frame in group]
    if any(box is None for box in bounds):
        raise ValueError(f"{page} has an empty assistant frame")
    box = (min(b[0] for b in bounds), min(b[1] for b in bounds),
           max(b[2] for b in bounds), max(b[3] for b in bounds))

    x, y, width, height = placement
    result = {}
    for state, group in frames.items():
        result[state] = {"first": len(sprites.entries), "count": len(group)}
        for frame in group:
            art = frame.crop(box).resize((width, height), Image.Resampling.NEAREST)
            sprites.add(indexed_rgb(art, 192), x, y, indexed=True)
    result["ring"] = result["wake"]
    return result, tuple(intervals[s] for s in ("idle", "wake", "wake", "ack"))


def clock_digits(sprites, font_path):
    first = len(sprites.entries)
    face = ImageFont.truetype(font_path, 146)
    for ch in "0123456789:":
        width = 15 if ch == ":" else 30
        canvas = Image.new("L", (width * 3, 45 * 3))
        ImageDraw.Draw(canvas).text((canvas.width // 2, canvas.height // 2), ch,
                                     font=face, fill=255, anchor="mm")
        mask = canvas.filter(ImageFilter.MinFilter(5)).resize((width, 45), Image.Resampling.LANCZOS)
        art = Image.new("RGBA", mask.size, WHITE)
        art.putalpha(mask)
        sprites.add(art)
    return first, first + 10


def car_sprite(proof):
    return cutout(proof, (80, 117, 108, 142), [
        (7,3),(10,1),(14,1),(17,4),(17,7),(15,9),(17,11),(20,14),
        (24,15),(27,18),(27,20),(25,22),(21,23),(18,23),(16,22),
        (8,22),(7,24),(4,24),(2,22),(1,20),(1,17),(3,14),(4,11),
        (7,9),(6,7),
    ])


def add_progress(sprites, clean, proof, font_path):
    first = len(sprites.entries)
    bar = clean.crop(BAR_BOX)
    base = np.array(bar)
    # Restore the small area occupied by the proof's baked 0%.
    base[10:18, 136:153] = base[10:18, 129:130]
    bright = np.asarray(bar, dtype=np.float32).mean(axis=2)
    levels = np.interp(np.arange(bar.height), (7, 9, 15, 20), (252, 236, 207, 171))
    ticks = np.clip(bright - 43, 0, 100)
    red = np.empty_like(base)
    red[..., 0] = np.clip(levels[:, None] + ticks * .45, 0, 255)
    red[..., 1] = np.clip(np.interp(np.arange(bar.height), (7, 12, 20), (78, 24, 7))[:, None]
                          + ticks * .60, 0, 255)
    red[..., 2] = red[..., 1] // 2

    track = Image.new("1", bar.size)
    ImageDraw.Draw(track).rounded_rectangle((2, 8, 134, 19), radius=5, fill=1)
    inside = np.asarray(track, dtype=bool)
    x = np.arange(bar.width)
    driver = car_sprite(proof).resize((25, 21), Image.Resampling.LANCZOS)
    font = ImageFont.truetype(font_path, 9)
    for percent in range(101):
        position = 2 + round(percent * 132 / 100)
        filled = inside & (x <= position) if percent else np.zeros_like(inside)
        art = Image.fromarray(np.where(filled[..., None], red, base)).convert("RGBA")
        left = min(110, max(1, position - driver.width // 2))
        art.alpha_composite(driver, (left, 0))
        ImageDraw.Draw(art).text((144, 14), f"{percent}%", font=font,
                                 fill=WHITE, anchor="mm")
        sprites.add(indexed_rgb(art, 192), *BAR_BOX[:2], indexed=True)
    return first


def add_timer_labels(sprites, font_path):
    first = len(sprites.entries)
    heading = ImageFont.truetype(font_path, 11)
    caption = ImageFont.truetype(font_path, 10)
    for head, sub in (("剩余时间", "任务倒计时"), ("已用时间", "正计时")):
        for name, face, y, height in ((head, heading, 48, 16), (sub, caption, 105, 13)):
            art = Image.new("RGBA", (92, height))
            ImageDraw.Draw(art).text((46, height // 2), name, font=face,
                                     fill=WHITE, anchor="mm")
            sprites.add(art, 113, y)
    return first


def add_alarm_face(sprites, clean, font_path):
    first = len(sprites.entries)
    blank = clean.crop(ALARM_FACE).convert("RGBA")
    off = blank.copy()
    face = ImageFont.truetype(font_path, 50)
    ImageDraw.Draw(off).text((off.width // 2, off.height // 2), "AL--",
                             font=face, fill=DARK, anchor="mm")
    sprites.add(indexed_rgb(off, 128), *ALARM_FACE[:2], indexed=True)
    sprites.add(indexed_rgb(blank, 128), *ALARM_FACE[:2], indexed=True)
    return first


def field(box, font=0):
    return {"box": box, "font": font, "color": DARK, "centered": True}


def make_layout(sprites, source, alarm_clean, text_font, bold_font):
    clock = clock_digits(sprites, text_font)
    alarm = digits(sprites, bold_font, 61, (36, 50), DARK)
    countdown = digits(sprites, bold_font, 55, (29, 41), WHITE)
    tags = len(sprites.entries)
    tag_face = ImageFont.truetype(bold_font, 19)
    for n in "123":
        sprites.add(glyph(n, tag_face, DARK, (12, 22)))

    proof = read_background(source, "时间")
    icons = {}
    for name, box in (("timer", (17, 8, 37, 30)), ("hourly", (47, 8, 75, 30)),
                      ("alarm", (81, 9, 106, 30))):
        icons[name] = {"at": list(box[:2]), "sprite": sprites.add(proof.crop(box).convert("RGBA"))}

    alarm_on = read_background(source, "闹钟_打开")
    weekdays = [None] * 4
    for n, y in ((5, 131), (6, 155), (7, 180)):
        box = (260, y, 301, y + 20)
        off = alarm_clean.crop(box).convert("RGBA")
        on = alarm_on.crop(box).convert("RGBA") if n == 5 else off.copy()
        if n != 5:
            draw = ImageDraw.Draw(on)
            draw.rounded_rectangle((4, 0, 35, 19), radius=8, fill="#a3d981")
            draw.text((20, 10), f"1-{n}", font=tag_face.font_variant(size=15),
                      fill="#32531c", anchor="mm")
        weekdays.append({"at": list(box[:2]), "on": sprites.add(on), "off": sprites.add(off)})

    morning, morning_ms = add_robot(sprites, source, "时间", (243, 10, 65, 100))
    task, task_ms = add_robot(sprites, source, "倒计时", (245, 53, 69, 103))
    bell, bell_ms = add_robot(sprites, source, "闹钟", (55, 100, 68, 105))
    main = {
        "numbers": row([97, 127, 157, 172, 202], 157, clock),
        "date": field([139, 38, 96, 16]),
        "weekday": field([139, 55, 96, 16]),
        "lunar": field([139, 72, 96, 16]),
        "lunar_prefix": True,
        "temperature": field([52, 104, 52, 20], 1),
        "humidity": field([52, 54, 52, 20], 1),
        "temperature_label": field([53, 88, 50, 16]),
        "humidity_label": field([53, 38, 50, 16]),
        "status_icons": icons,
        "robot": morning,
    }
    timer = {
        "digits": {"y": 64, "short_x": [97, 126, 155, 170, 199],
                   "long_x": [82, 111, 140, 169, 184, 213],
                   "clear": [82, 64, 160, 41], "digits": countdown[0], "colon": countdown[1]},
        "title": {"center": 160, "y": 16, "font": 0, "color": WHITE, "rules": [None, None]},
        "progress": {"type": "hidden"},
        "buttons": {"centers": [78, 160, 242], "y": 220, "font": 0, "color": WHITE},
        "robot": task,
    }
    alarm_page = {
        "numbers": row([22, 62, 102, 118, 158], 39, alarm),
        "slot": {"sprites": tags, "at": [281, 55]},
        "weekdays": weekdays,
        "robot": bell,
    }
    profile = {"version": 1, "main": main, "countdown": timer, "alarm": alarm_page}
    return profile, (*morning_ms, *task_ms, *bell_ms)


def pack(args):
    source = args.source
    names = ("时间（抠图）", "倒计时_初始状态（抠图）", "闹钟_打开（抠图）")
    home, timer, alarm = [read_background(source, name) for name in names]
    sprites = Sprites()
    profile, intervals = make_layout(sprites, source, alarm, args.text_font, args.digits_font)
    progress = add_progress(sprites, timer, read_background(source, "倒计时_初始状态"),
                            args.digits_font)
    labels = add_timer_labels(sprites, args.text_font)
    alarm_face = add_alarm_face(sprites, alarm, args.digits_font)
    output = args.output or SKIN_ROOT / "out" / f"flash_simple_{args.flash_mib}m.bin"
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as staging:
        font = compile_font(Path(staging), args.text_font.resolve(), profile, extra_text="温度湿度")
        spr, cntl, skin, icons = ui_layout.blocks(profile, sprites.pack(), font, source,
                                                  include_status_icons=True)

    simple = container(b"SIMP", struct.pack("<15H", progress, labels, alarm_face, *intervals))
    header = struct.pack("<4s7I", b"HTUI", 1, BG_OFF, BG_BYTES * 3,
                         FONT_OFF, CONFIG_OFF - FONT_OFF, CONFIG_OFF, SPR_OFF - CONFIG_OFF)
    cfg = bytes((80, 8, 0, 7, 0, 1)) + bytes(10)
    conf = struct.pack("<4sIII", b"CONF", 1, len(cfg), zlib.crc32(cfg)) + cfg
    records = [(0, header + struct.pack("<I", zlib.crc32(header))), (countdown_layout.OFFSET, cntl),
               (ui_layout.OFFSET, skin), (ui_layout.STATUS_ICONS_OFFSET, icons), (0x600, simple),
               (FONT_OFF, font), (CONFIG_OFF, conf), (SPR_OFF, spr)]
    records.extend((BG_OFF + i * BG_BYTES, rgb565(bg)) for i, bg in enumerate((home, timer, alarm)))
    image = bytearray(b"\xff" * (args.flash_mib << 20))
    end = 0
    for offset, data in sorted(records):
        if offset < end or offset + len(data) > len(image):
            raise ValueError(f"overlap or overflow at {offset:#x}, end {offset + len(data):#x}")
        end = offset + len(data)
        image[offset:end] = data
    with tempfile.NamedTemporaryFile(dir=output.parent, suffix=".tmp", delete=False) as staging:
        staged = Path(staging.name)
        try:
            staging.write(image)
            staging.close()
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

