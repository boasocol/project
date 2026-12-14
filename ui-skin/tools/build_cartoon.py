"""Pack the three supplied cartoon screens and a lap of the countdown track."""

import argparse
from functools import lru_cache
import math
import os
from pathlib import Path
from statistics import median
import struct
import tempfile
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageSequence

from build_chase import container, cutout, lcd_tile
from build_seasons import (BG_BYTES, BG_OFF, CONFIG_OFF, FONT_OFF, SKIN_ROOT, SPR_OFF,
                           Sprites, compile_font, countdown_layout, digits, glyph,
                           read_background, rgb565, row, transparent_frame, ui_layout)


TILE = 16
START_ANGLE = 0.61
CENTER_X, CENTER_Y = 160, 163
RADIUS_X, RADIUS_Y = 131, 36
TIMER_ROBOT = (11, 43, 47, 53)
TIMER_HUD = (72, 51, 247, 96)
NAVY = "#17345E"
BROWN = "#582A15"

# Trace the asphalt on the clean image, inside the red and white kerbs.
TRACK_OUTER = [
    (9,157),(16,147),(27,136),(46,128),(70,122),(99,118),(128,116),(161,116),
    (195,117),(225,120),(255,125),(281,136),(298,146),(307,158),(310,170),
    (307,181),(298,190),(280,197),(254,203),(218,208),(181,210),(142,210),
    (101,208),(66,203),(39,196),(22,185),(12,176),(8,167),
]
TRACK_INNER = [
    (48,163),(56,149),(75,141),(98,137),(125,135),(155,134),(187,135),
    (221,138),(247,144),(263,151),(270,162),(268,172),(251,179),(226,184),
    (197,187),(165,188),(134,187),(105,185),(79,180),(60,173),
]
# Keep the standalone flag and the painted start line readable.
FLAG = [(239,133),(252,126),(264,130),(251,140)]


def car_sprite(source):
    proof = read_background(source, "倒计时_初始状态")
    return cutout(proof, (207,98,266,148), [
        (12,16),(13,12),(15,9),(17,7),(21,5),(25,3),(29,1.5),(32,3),
        (34,6),(34,8),(35,10),(36,14),(36,16),(37,19),(38,20),(40,18),
        (42,18),(43,19),(42,22),(40,23),(39,25),(43,25),(47,27),(50,29),
        (52,32),(54,34),(55,37),(54,39),(51,41),(48,42),(48,45),(45,46),
        (42,45),(41,43),(36,44),(32,44),(29,43),(27,41),(23,41),(20,40),
        (17,40),(14,39),(13,37),(13,34),(14,32),(16,30),(17,29),(18,28),
        (15,27),(13,28),(13,26),(15,24),(14,22),(12,20),
    ])


def track_progress():
    mask = Image.new("L", (320, 240))
    draw = ImageDraw.Draw(mask)
    draw.polygon(TRACK_OUTER, fill=255)
    draw.polygon(TRACK_INNER, fill=0)
    draw.polygon(FLAG, fill=0)
    yy, xx = np.indices((240, 320))
    angle = np.arctan2((xx-CENTER_X) / RADIUS_X, (CENTER_Y-yy) / RADIUS_Y)
    return np.asarray(mask) != 0, np.mod(angle - START_ANGLE, math.tau) / math.tau


def frame_renderer(clean, car):
    base = np.asarray(clean)
    gray = ((base.astype(np.uint16) @ np.array([77,150,29], dtype=np.uint16)) >> 8)[..., None]
    road, travelled_at = track_progress()

    @lru_cache(maxsize=32)
    def pose(width, right):
        height = round(car.height * width / car.width)
        scaled = car.resize((width,height), Image.Resampling.LANCZOS)
        return scaled if right else scaled.transpose(Image.Transpose.FLIP_LEFT_RIGHT)

    def picture(progress):
        shaded = road & (travelled_at <= progress) if progress else np.zeros_like(road)
        image = Image.fromarray(np.where(shaded[...,None], gray, base).astype(np.uint8)).convert("RGBA")
        angle = START_ANGLE + math.tau * progress
        near = (1.0 - math.cos(angle)) / 2.0
        x = round(CENTER_X + RADIUS_X * math.sin(angle))
        y = round(CENTER_Y - RADIUS_Y * math.cos(angle))
        sprite = pose(round(38 + 13 * near), math.cos(angle) >= 0.0)
        left = min(max(0,x-sprite.width//2),320-sprite.width)
        top = max(96, y-round(sprite.height*0.83))
        image.alpha_composite(sprite,(left,top))
        return image.convert("RGB")
    return picture


def pixels(image):
    return np.frombuffer(rgb565(image), dtype="<u2").reshape(240,320)[::-1]


def race_tiles(clean, picture, frame_count):
    maps = np.zeros((frame_count,15,20), dtype="<u2")
    base = pixels(clean)
    frames = np.stack([pixels(picture(i/(frame_count-1))) for i in range(frame_count)])
    changed = np.any(frames != base, axis=0)
    tiles = {}
    rx,ry,rw,rh = TIMER_ROBOT
    hx,hy,hr,hb = TIMER_HUD
    protected = ((rx,ry,rx+rw,ry+rh),(hx,hy,hr,hb))
    for y in range(0,240,TILE):
        for x in range(0,320,TILE):
            patch = np.s_[y:y+TILE,x:x+TILE]
            if not changed[patch].any():
                continue
            if any(x < r and x+TILE > l and y < b and y+TILE > t for l,t,r,b in protected):
                raise ValueError(f"race tile at {x},{y} overlaps timer numbers or robot")
            for index,frame in enumerate(frames):
                data = lcd_tile(frame[patch])
                maps[index,y//TILE,x//TILE] = tiles.setdefault(data,len(tiles)+1)
    return maps.tobytes(), b"".join(tiles), len(tiles)


def add_robot(sprites, source, names, placement):
    groups, intervals = {}, {}
    frames = {}
    for state, name in zip(("idle","wake","ack"), names):
        with Image.open(source/(name+".gif")) as gif:
            frames[state] = [transparent_frame(frame) for frame in ImageSequence.Iterator(gif)]
            durations = [frame.info.get("duration",250) for frame in ImageSequence.Iterator(gif)]
            intervals[state] = max(20,min(2000,round(median(durations))))
    bounds = [frame.getbbox() for group in frames.values() for frame in group]
    if any(box is None for box in bounds):
        raise ValueError("an assistant frame is empty")
    crop = (min(b[0] for b in bounds),min(b[1] for b in bounds),
            max(b[2] for b in bounds),max(b[3] for b in bounds))
    x,y,w,h = placement
    for state,group in frames.items():
        groups[state] = {"first":len(sprites.entries),"count":len(group)}
        for frame in group:
            cropped = frame.crop(crop)
            cropped.thumbnail((w,h),Image.Resampling.LANCZOS)
            stamp = Image.new("RGBA",(w,h))
            stamp.alpha_composite(cropped,((w-cropped.width)//2,h-cropped.height))
            sprites.add(stamp,x,y)
    groups["ring"] = groups["wake"]
    return groups,tuple(intervals[state] for state in ("idle","wake","wake","ack"))


def text_slot(box, color=NAVY, font=2):
    return {"box":box,"font":font,"color":color,"centered":True}


def draw_alarm_label(art, font_path):
    face = ImageFont.truetype(font_path, 17)
    draw = ImageDraw.Draw(art)
    draw.text((209,194),"语音助手",font=face,fill="#FFF5CD",anchor="mm")


def build_layout(sprites, source, fonts, main_proof, alarm_clean):
    text_font, digits_font = fonts
    home = digits(sprites, digits_font, 44, (31,39), NAVY)
    alarm = digits(sprites, digits_font, 58, (37,46), "#123C82")
    timer = digits(sprites, digits_font, 56, (32,45), "#0555BE")
    tag = len(sprites.entries)
    tag_face = ImageFont.truetype(digits_font,23)
    for n in "123":
        sprites.add(glyph(n,tag_face,BROWN,(15,20)))

    large_face = ImageFont.truetype(digits_font,22)
    alarm_schedule = len(sprites.entries)
    for days in range(5,8):
        for color in ("#81786F",BROWN):
            sprites.add(glyph(f"1-{days}",large_face,color,(52,22)),230,105)

    small_face = ImageFont.truetype(digits_font,11)
    weekdays = [None]*4
    for n, x, width in ((5,221,21),(6,247,21),(7,272,23)):
        box = (x,138,x+width,155)
        off = alarm_clean.crop(box).convert("RGBA")
        on = off.copy()
        d = ImageDraw.Draw(on)
        d.rounded_rectangle((0,0,width-1,16),radius=8,fill="#4E8C29")
        d.text((width//2,8),f"1-{n}",font=small_face,fill="white",anchor="mm")
        weekdays.append({"at":list(box[:2]),"on":sprites.add(on),"off":sprites.add(off)})

    statuses = {}
    for name, box in (("timer",(78,0,105,29)),("hourly",(113,0,147,28)),("alarm",(154,0,181,30))):
        statuses[name] = {"at":list(box[:2]),"sprite":sprites.add(main_proof.crop(box).convert("RGBA"))}

    mr, mm = add_robot(sprites, source, ("时间_休眠","时间_唤醒","接收指令"), (69,94,48,61))
    tr, tm = add_robot(sprites, source, ("倒计时_休眠","倒计时_唤醒","倒计时_接收指令"), TIMER_ROBOT)
    ar, am = add_robot(sprites, source, ("闹钟_休眠","闹钟_唤醒","闹钟_接收指令"), (109,167,59,52))

    main = {
        "numbers":row([87,118,149,163,194],28,home),
        "date":text_slot([82,189,156,19],BROWN,1),
        "weekday":text_slot([80,208,61,16],BROWN,0),
        "lunar":text_slot([141,208,112,16],BROWN,0),
        "lunar_prefix":True,
        "temperature":text_slot([267,112,49,21],NAVY,2),
        "humidity":text_slot([271,151,45,22],NAVY,2),
        "status_icons":statuses,"robot":mr,
    }
    countdown = {
        "digits":{"y":51,"short_x":[87,121,155,169,203],
                  "long_x":[72,104,136,168,182,214],
                  "clear":[72,51,175,45],"digits":timer[0],"colon":timer[1]},
        "title":{"center":160,"y":16,"font":0,"color":NAVY,"rules":[None,None]},
        "progress":{"type":"hidden"},
        "buttons":{"centers":[78,160,242],"y":221,"font":0,"color":NAVY},
        "robot":tr,
    }
    alarm_page = {"numbers":row([76,114,152,166,204],32,alarm),
                  "slot":{"sprites":tag,"at":[179,104]},
                  "weekdays":weekdays,"robot":ar}
    return ({"version":1,"main":main,"countdown":countdown,"alarm":alarm_page},
            (*mm,*tm,*am),alarm_schedule)


def pack(args):
    main, timer, alarm = [read_background(args.source,name) for name in
                         ("时间（抠图）","倒计时_初始状态（抠图）","闹钟（抠图）")]
    draw_alarm_label(alarm,args.digits_font)
    sprites = Sprites()
    profile, timing, schedule = build_layout(sprites,args.source,(args.text_font,args.digits_font),
                                              read_background(args.source,"时间1"),alarm)
    output = args.output or SKIN_ROOT/"out"/f"flash_cartoon_{args.flash_mib}m.bin"
    output.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        font = compile_font(Path(tmp),args.text_font.resolve(),profile,extra_text="")
        spr,cntl,skin,icons = ui_layout.blocks(profile,sprites.pack(),font,args.source,
                                               include_status_icons=True)

    make_frame = frame_renderer(timer,car_sprite(args.source))
    image_size = args.flash_mib << 20
    maps_offset = (SPR_OFF+len(spr)+255)&~255
    frame_choices = (241,) if args.flash_mib == 8 else (97,81,65,49,37,25)
    for frames in frame_choices:
        maps,tiles,tile_count = race_tiles(timer,make_frame,frames)
        tiles_offset = (maps_offset+len(maps)+511)&~511
        if tiles_offset+len(tiles) <= image_size:
            break
    else:
        raise ValueError(f"race requires {tiles_offset+len(tiles):#x} bytes; Flash is {image_size:#x}")
    race = container(b"CART",struct.pack("<2I16H",maps_offset,tiles_offset,frames,tile_count,
                                          *timing,schedule,0))
    header = struct.pack("<4s7I",b"HTUI",1,BG_OFF,BG_BYTES*3,FONT_OFF,CONFIG_OFF-FONT_OFF,
                         CONFIG_OFF,SPR_OFF-CONFIG_OFF)
    conf = bytes((80,8,0,7,0,1))+bytes(10)
    config = struct.pack("<4sIII",b"CONF",1,len(conf),zlib.crc32(conf))+conf
    regions = [(0,header+struct.pack("<I",zlib.crc32(header))),(countdown_layout.OFFSET,cntl),
               (ui_layout.OFFSET,skin),(ui_layout.STATUS_ICONS_OFFSET,icons),(0x600,race),
               (FONT_OFF,font),(CONFIG_OFF,config),(SPR_OFF,spr),(maps_offset,maps),(tiles_offset,tiles)]
    regions.extend((BG_OFF+i*BG_BYTES,rgb565(art)) for i,art in enumerate((main,timer,alarm)))
    image = bytearray(b"\xff"*image_size)
    end = 0
    for offset,data in sorted(regions):
        if offset < end or offset+len(data) > image_size:
            raise ValueError(f"partition overlap or overflow at {offset:#x}")
        end = offset+len(data)
        image[offset:end] = data
    with tempfile.NamedTemporaryFile(dir=output.parent,suffix=".tmp",delete=False) as handle:
        staged = Path(handle.name)
        try:
            handle.write(image)
            handle.close()
            os.replace(staged,output)
        finally:
            staged.unlink(missing_ok=True)
    if args.preview:
        sheet = Image.new("RGB",(3*320,2*240))
        for i,p in enumerate((0,.2,.4,.6,.8,1)):
            sheet.paste(make_frame(p),((i%3)*320,(i//3)*240))
        sheet.save(args.preview)
    print(f"{output}: {image_size:,} bytes, {frames} race frames, {tile_count} tiles, end {end:#x}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source",type=Path)
    parser.add_argument("--flash-mib",type=int,choices=(2,8),default=8)
    parser.add_argument("--text-font",type=Path,default=SKIN_ROOT/"assets/fonts/SourceHanSansSC-Medium.otf")
    parser.add_argument("--digits-font",type=Path,default=SKIN_ROOT/"assets/fonts/SourceHanSansSC-Bold.otf")
    parser.add_argument("--output",type=Path)
    parser.add_argument("--preview",type=Path)
    args = parser.parse_args()
    try:
        pack(args)
    except (OSError,ValueError) as error:
        parser.exit(1,f"{error}\n")


if __name__ == "__main__":
    main()

