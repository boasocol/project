"""Build a 2 MiB or 8 MiB 国风四季 image directly from the supplied art."""

import argparse
from itertools import accumulate
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageSequence

SKIN_ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SKIN_ROOT / "scripts"))
import countdown_layout
import ui_layout

SIZE = (320, 240)
BG_BYTES = 320 * 240 * 2
BG_OFF, FONT_OFF, CONFIG_OFF, SPR_OFF = 0x1000, 0x72000, 0x100000, 0x110000
BANK_OFF, FLASH_BYTES = 0x600000, 0x800000
COMPACT_BANK_OFF, COMPACT_FONT_OFF, COMPACT_CONFIG_OFF = 0x72000, 0xE3000, 0x10A000
INDEXED_FLAG = 0x80000000
BROWN, DIM = "#572D10", "#B5B0A4"
SEASONS = ("春", "夏", "秋", "冬")
TIMER_BUBBLES = (
    "主人，计晷开始啦\n需要提醒您吗",
    "夏荷初绽，\n计晷仍在前行。",
    "秋叶渐红，\n计晷还有一程。",
    "冬雪轻落，\n计晷即将结束。",
    "春风拂面，\n流晷开始记时。",
    "夏荷正盛，\n流晷已过半小时。",
    "秋叶染红，\n流晷已过一小时。",
    "冬雪轻落，\n流晷已过一个半小时。",
    "冬雪轻落，\n流晷已满两小时。",
)
IDLE_TIMER_BUBBLE = "四季更迭，\n静候新章启"
SPRING_TIMER_BUBBLE = "春风初暖，\n计晷已启。"


def read_background(source, name):
    with Image.open(source / (name + ".png")) as art:
        if art.size != SIZE:
            raise ValueError(f"{name} must be 320×240")
        return art.convert("RGB")


def rgb565(rgb):
    r, g, b = np.asarray(rgb, dtype=np.uint16)[::-1, :, :3].transpose(2, 0, 1)
    return ((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3)).astype("<u2").tobytes()


class Sprites:
    def __init__(self):
        self.entries = []
        self.payload = bytearray()
        self.indexed_frames = {}

    def add(self, image, x=0, y=0, *, indexed=False):
        w, h = image.size
        if not (0 <= x and x + w <= 320 and 0 <= y and y + h <= 240):
            raise ValueError(f"sprite outside screen: {x}, {y}, {w}, {h}")
        if indexed:
            po, mo = self.add_indexed_frame(image)
        else:
            po = len(self.payload)
            self.payload.extend(rgb565(image))
            mo = len(self.payload)
            alpha = np.asarray(image, dtype=np.uint16)[::-1, :, 3]
            alpha = (alpha * 15 + 127) // 255
            if w & 1:
                alpha = np.pad(alpha, ((0, 0), (0, 1)))
            self.payload.extend(((alpha[:, ::2] << 4) | alpha[:, 1::2]).astype(np.uint8).tobytes())
        self.entries.append((w, h, x, y, po, mo))
        return len(self.entries) - 1

    def add_indexed_frame(self, image):
        alpha = np.asarray(image)[::-1, :, 3]
        if np.any((alpha != 0) & (alpha != 255)):
            raise ValueError("indexed GIF frames need binary coverage")
        opaque = alpha != 0
        pixels = np.frombuffer(rgb565(image), dtype="<u2").reshape(alpha.shape)
        colors, indices = np.unique(pixels[opaque], return_inverse=True)
        if len(colors) > 255:
            raise ValueError("GIF frame exceeds 255 visible RGB565 colors")
        index_image = np.zeros(alpha.shape, dtype=np.uint8)
        index_image[opaque] = indices + 1
        palette = np.zeros(256, dtype="<u2")
        palette[1:1 + len(colors)] = colors
        row_data, palette_data = index_image.tobytes(), palette.tobytes()
        key = (image.size, row_data, palette_data)
        if key not in self.indexed_frames:
            po = len(self.payload)
            self.payload.extend(row_data)
            mo = len(self.payload)
            self.payload.extend(palette_data)
            self.indexed_frames[key] = po | INDEXED_FLAG, mo
        return self.indexed_frames[key]

    def pack(self):
        start = 16 + 16 * len(self.entries)
        headers = (struct.pack("<HHhhII", w, h, x, y, po + start, mo + start)
                   for w, h, x, y, po, mo in self.entries)
        return struct.pack("<4sIII", b"SPR1", 1, len(self.entries), 4) + b"".join(headers) + self.payload


def glyph(text, face, ink, cell, top=None):
    left, asc, right, bottom = face.getbbox(text)
    shape = Image.new("RGBA", (right - left, bottom - asc))
    ImageDraw.Draw(shape).text((-left, -asc), text, font=face, fill=ink)
    shape.thumbnail((cell[0] - 2, cell[1]), Image.Resampling.LANCZOS)
    result = Image.new("RGBA", cell)
    result.paste(shape, ((cell[0] - shape.width) // 2,
                         (cell[1] - shape.height) // 2 if top is None else top))
    return result


def digits(sprites, font_path, size, cell, ink):
    face = ImageFont.truetype(font_path, size)
    first = len(sprites.entries)
    for char in "0123456789":
        sprites.add(glyph(char, face, ink, cell))
    colon = sprites.add(glyph(":", face, ink, (14, cell[1])))
    return first, colon


def transparent_frame(frame, *, preserve_warm_whites=False):
    rgba = frame.convert("RGBA")
    if rgba.getextrema()[3][0] != 255:
        return rgba
    # Some GIFs export a white canvas. Preserve enclosed whites in the character.
    rgb = np.asarray(rgba)[:, :, :3]
    light = rgb.min(axis=2) >= 240
    if preserve_warm_whites:
        # The alarm GIFs use a neutral white canvas and warm highlights on the sleeves.
        light &= (rgb.max(axis=2) - rgb.min(axis=2)) <= 3
    blank = Image.fromarray(np.where(light, 255, 0).astype(np.uint8))
    padded = Image.new("L", (blank.width + 2, blank.height + 2), 255)
    padded.paste(blank, (1, 1))
    if preserve_warm_whites:
        # These alarm poses are cropped at the bottom through the sleeves.
        ImageDraw.Draw(padded).line((0, blank.height + 1, blank.width + 1, blank.height + 1), fill=0)
    ImageDraw.floodfill(padded, (0, 0), 128)
    connected = np.asarray(padded)[1:-1, 1:-1] == 128
    rgba.putalpha(Image.fromarray(np.where(connected, 0, 255).astype(np.uint8)))
    return rgba


def animation(sprites, source, page, *, indexed=False):
    animations = {}
    ack_label = "接收指令" if (source / f"{page}_接收指令.gif").is_file() else "接受指令"
    for state, label in (("idle", "休眠"), ("wake", "唤醒"), ("ack", ack_label)):
        with Image.open(source / f"{page}_{label}.gif") as gif:
            frames, durations = [], []
            for frame in ImageSequence.Iterator(gif):
                durations.append(max(1, frame.info.get("duration", 250)))
                frames.append(transparent_frame(frame, preserve_warm_whites=page == "闹钟"))
        animations[state] = (frames, durations)
    boxes = [frame.getbbox() for frames, _ in animations.values() for frame in frames]
    if any(box is None for box in boxes):
        raise ValueError(f"{page} animation has an empty frame")
    group = (min(b[0] for b in boxes), min(b[1] for b in boxes),
             max(b[2] for b in boxes), max(b[3] for b in boxes))
    groups = {}
    for state, (frames, durations) in animations.items():
        edges = list(accumulate(durations))
        groups[state] = {"first": len(sprites.entries), "count": 16}
        index = 0
        for slot in range(16):
            target = slot * edges[-1] / 16
            while target >= edges[index]:
                index += 1
            sprites.add(frames[index].crop(group), *group[:2], indexed=indexed)
        print(f"{page}/{state} {len(frames)} frames, sprite rect {group}")
    groups["ring"] = groups["wake"]
    return groups


def bubble(area, default, font=1, lines=2):
    return {"area": area, "default_text": default, "font": font, "small_font": 0,
            "lines": lines, "line_height": 18, "color": BROWN, "centered": True}


def text(box, font=2):
    return {"box": box, "font": font, "color": BROWN, "centered": True}


def row(coordinates, y, group):
    return {"x": coordinates, "y": y, "digits": group[0], "colon": group[1]}


def icon(sprites, im, box):
    cut = im.crop(box).convert("RGBA")
    # The supplied full-screen proof has a slightly different paper color. Extract only brown ink.
    pixels = np.asarray(cut, dtype=np.int16)
    ink = np.clip((180 - pixels[:, :, 1]) * 4, 0, 255).astype(np.uint8)
    layer = Image.new("RGBA", cut.size, BROWN)
    layer.putalpha(Image.fromarray(ink))
    return {"at": list(box[:2]), "sprite": sprites.add(layer)}


def compile_font(directory, face, profile, timer_messages=TIMER_BUBBLES):
    (directory / ui_layout.LAYOUT_FILE).write_text(json.dumps(profile, ensure_ascii=False), encoding="utf-8")
    manifest = directory / "fonts.txt"
    timer_text = "计晷流晷" + "".join(timer_messages).replace("\n", "")
    manifest.write_text(f"font_face = {face}\nfont_sizes = 12,14,16,20,27\n"
                        f"font_bits = 4\nfont_ss = 2\ntext_extra = {timer_text}\n",
                        encoding="utf-8")
    env = dict(os.environ, UI_SRC=str(directory), UI_MANIFEST=str(manifest), UI_DIG=str(directory),
               UI_FL=str(directory), UI_IMG=str(directory / "unused.bin"))
    subprocess.run([sys.executable, str(SKIN_ROOT / "scripts/build_px_font.py")], env=env, check=True)
    return (directory / "px_font.bin").read_bytes()


def pack(source, face, numeral_face, output, flash_mib):
    compact = flash_mib == 2
    flash_bytes = 0x200000 if compact else FLASH_BYTES
    bank_off = COMPACT_BANK_OFF if compact else BANK_OFF
    font_off = COMPACT_FONT_OFF if compact else FONT_OFF
    config_off = COMPACT_CONFIG_OFF if compact else CONFIG_OFF
    sprite_end = flash_bytes if compact else bank_off
    if (source / "时间.png").is_file() or (source / "时间（抠图）.png").is_file():
        main_name = "时间"
        temperature = text([266, 165, 48, 18], 2)
        humidity = text([269, 197, 44, 18], 2)
        output_version = "_v3" if (source / "时间_接收指令.gif").is_file() else "_v2"
    else:
        main_name = "时间_春"
        temperature = text([268, 167, 42, 16], 0)
        humidity = text([268, 201, 42, 16], 0)
        output_version = ""
    timer_messages = TIMER_BUBBLES
    if output_version == "_v3" and (source / "倒计时.png").is_file():
        output_version = "_v4"
        timer_messages = (SPRING_TIMER_BUBBLE, *timer_messages[1:], IDLE_TIMER_BUBBLE)
    if output is None:
        output = SKIN_ROOT / "out" / f"flash_seasons{output_version}_{flash_mib}m.bin"

    clean_main = read_background(source, f"{main_name}（抠图）")
    main_proof = read_background(source, main_name)
    clean_alarm = read_background(source, "闹钟_打开（抠图）")
    alarm_off = read_background(source, "闹钟_关闭")
    timer = [read_background(source, f"倒计时_{name}（抠图）") for name in SEASONS]
    # Autumn lacks the small seconds badge. Reuse the spring badge at the winter anchor.
    badge_box = (237, 79, 278, 110)
    badge = timer[0].crop(badge_box)
    mask = Image.new("L", badge.size)
    ImageDraw.Draw(mask).polygon([(1, 8), (8, 1), (33, 1), (40, 8),
                                  (40, 22), (33, 29), (8, 29), (1, 22)], fill=255)
    timer[2].paste(badge, (241, 79), mask)
    seconds = [(244, 82), (230, 84), (248, 82), (248, 82)]

    sprites = Sprites()
    main_digits = digits(sprites, numeral_face, 62, (36, 56), BROWN)
    alarm_digits = digits(sprites, numeral_face, 69, (40, 64), BROWN)
    alarm_dim = digits(sprites, numeral_face, 69, (40, 64), DIM)
    timer_digits = digits(sprites, numeral_face, 69, (40, 64), BROWN)
    tags = len(sprites.entries)
    tag_face = ImageFont.truetype(face, 22)
    for suffix in "壹贰叁":
        sprites.add(glyph("司晷" + suffix, tag_face, BROWN, (96, 25)))
    weekday = [None] * 7
    for i, (x, w) in enumerate(((177, 29), (208, 29), (239, 29)), 4):
        box = (x, 130, x + w, 152)
        on = sprites.add(clean_alarm.crop(box).convert("RGBA"))
        off = sprites.add(alarm_off.crop(box).convert("RGBA"))
        weekday[i] = {"at": [x, 130], "on": on, "off": off}
    status = {}
    for name, box in (("timer", (110, 8, 130, 29)), ("hourly", (149, 8, 178, 29)),
                      ("alarm", (200, 8, 225, 29))):
        status[name] = icon(sprites, main_proof, box)

    main = {"numbers": row([85, 120, 155, 170, 205], 37, main_digits),
            "date": text([124, 92, 99, 19]), "weekday": text([124, 111, 99, 19]),
            "lunar": text([124, 130, 99, 20]), "lunar_prefix": True,
            "temperature": temperature, "humidity": humidity,
            "bubble": bubble([125, 171, 105], "春日渐暖，\n愿君舒心自在。", 0),
            "status_icons": status, "robot": animation(sprites, source, "时间", indexed=compact)}
    countdown = {
        "digits": {"y": 59, "short_x": [54, 94, 132, 145, 184], "long_x": [33, 69, 105, 141, 155, 193],
                   "clear": [33, 59, 200, 64], "digits": timer_digits[0], "colon": timer_digits[1]},
        "title": {"center": 159, "y": 13, "font": 4, "color": BROWN, "rules": [None, None]},
        "progress": {"type": "hidden"},
        # CNTL v1 retains button geometry for validation. The seasonal renderer skips the row.
        "buttons": {"centers": [82, 160, 238], "y": 128, "font": 0, "color": BROWN},
        "bubble": bubble([120, 156, 164], timer_messages[0], 2),
    }
    alarm = {"numbers": row([70, 111, 151, 166, 207], 40, alarm_digits),
             "slot": {"sprites": tags, "at": [111, 8]}, "weekdays": weekday,
             "bubble": bubble([115, 178, 152], "主人，需要设置闹钟吗？", 1, 1),
             "robot": animation(sprites, source, "闹钟", indexed=compact)}
    profile = {"version": 1, "main": main, "countdown": countdown, "alarm": alarm}

    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as directory:
        font = compile_font(Path(directory), face, profile, timer_messages)
        spr, cntl, skin, sico = ui_layout.blocks(profile, sprites.pack(), font, source,
                                                 include_status_icons=True)
        if compact:
            # CONF is located through HTUI. Grow the preceding font partition by whole sectors.
            config_off = max(config_off, (font_off + len(font) + 0xFFF) & ~0xFFF)
        if (SPR_OFF + len(spr) > sprite_end or font_off + len(font) > config_off
                or config_off + 32 > SPR_OFF):
            raise ValueError("sprites or fonts exceed their partitions")
        bg_addresses = [0] + [bank_off + i * BG_BYTES for i in range(3)]
        payload = struct.pack("<4I10H", *bg_addresses, *alarm_dim, *(p for xy in seconds for p in xy))
        seas = struct.pack("<4sHHI", b"SEAS", 1, len(payload), zlib.crc32(payload)) + payload
        header = struct.pack("<4s7I", b"HTUI", 1, BG_OFF, BG_BYTES * 3,
                             font_off, config_off - font_off, config_off, SPR_OFF - config_off)
        config = bytes((80, 8, 0, 7, 0, 1)) + bytes(10)
        conf = struct.pack("<4sIII", b"CONF", 1, len(config), zlib.crc32(config)) + config
        image = bytearray(b"\xff" * flash_bytes)
        regions = [(0, header + struct.pack("<I", zlib.crc32(header))),
                   (countdown_layout.OFFSET, cntl), (ui_layout.OFFSET, skin),
                   (ui_layout.STATUS_ICONS_OFFSET, sico), (0x600, seas),
                   (font_off, font), (config_off, conf), (SPR_OFF, spr)]
        font_measure = countdown_layout.Font(font)
        for i, message in enumerate(timer_messages):
            spec = dict(countdown["bubble"], default_text=message)
            _, record = ui_layout.bubble(spec, font_measure)
            block = struct.pack("<4sHHI", b"SBUB", 1, len(record), zlib.crc32(record)) + record
            regions.append((0x640 + i * len(block), block))
        for page, bg in enumerate((clean_main, timer[0], clean_alarm)):
            regions.append((BG_OFF + page * BG_BYTES, rgb565(bg)))
        for address, bg in zip(bg_addresses[1:], timer[1:]):
            regions.append((address, rgb565(bg)))
        end = 0
        for address, data in sorted(regions):
            if address < end or address + len(data) > len(image):
                raise ValueError(f"overlapping or out-of-range partition at {address:#x}")
            end = address + len(data)
            image[address:end] = data
    # Stage beside the destination so the file inherits its directory's Windows ACL.
    # Moving a file out of the private TemporaryDirectory kept its restricted ACL.
    staged = None
    try:
        with tempfile.NamedTemporaryFile(dir=output.parent, suffix=".tmp", delete=False) as handle:
            staged = Path(handle.name)
            handle.write(image)
        staged.replace(output)
    finally:
        if staged is not None:
            staged.unlink(missing_ok=True)
    print(f"{output} — {len(image):,} bytes, sprites {len(spr):,} bytes, last used 0x{end:X}")


if __name__ == "__main__":
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("source", type=Path)
    args.add_argument("--flash-mib", type=int, choices=(2, 8), default=8)
    args.add_argument("--output", type=Path)
    args.add_argument("--text-font", type=Path, default=SKIN_ROOT / "assets/fonts/LXGWWenKai-Medium.ttf")
    args.add_argument("--numeral-font", type=Path, default=SKIN_ROOT / "assets/fonts/SourceHanSerifCN-Bold.otf")
    options = args.parse_args()
    try:
        pack(options.source, options.text_font.resolve(), options.numeral_font.resolve(),
             options.output, options.flash_mib)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        args.exit(1, f"{error}\n")
