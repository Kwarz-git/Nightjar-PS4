#!/usr/bin/env python3
"""Draws the menu's font and logo, and the console's icon and background, from the upstream logo
and the Inter font (SIL Open Font License). The results are committed; run this to change them."""
import struct
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

PS4 = Path(__file__).resolve().parent.parent
APP = PS4 / "app"
LOGO = PS4.parent / "nightjar/fastlane/metadata/android/en-US/images/icon.png"
FONTS = Path("/usr/share/fonts/opentype/inter")
NIGHT, MOON, WHITE = (11, 10, 14), (206, 30, 73), (246, 245, 248)

# size in pixels, weight
SIZES = [(18, "Medium"), (24, "Medium"), (32, "SemiBold"), (52, "Bold")]
CHARS = [chr(c) for c in [*range(32, 127), *range(160, 256), 0x152, 0x153, 0x2019, 0x2022, 0x2026,
                          0x2039, 0x203A, 0x2191, 0x2193]]


def font(weight, size):
    return ImageFont.truetype(str(FONTS / f"Inter-{weight}.otf"), size)


def write_font():
    # For each size: u32 glyph count, then per glyph u32 code, i16 left, top, width, height,
    # advance, u32 offset of its coverage bytes, counted from the start of the file.
    tables, bitmaps = [], bytearray()
    head = sum(4 + len(CHARS) * 18 for _ in SIZES)
    for size, weight in SIZES:
        face = font(weight, size)
        table = bytearray(struct.pack("<I", len(CHARS)))
        for char in CHARS:
            left, top, right, bottom = face.getbbox(char)
            width, height = max(right - left, 0), max(bottom - top, 0)
            glyph = Image.new("L", (width, height))
            if width and height:
                ImageDraw.Draw(glyph).text((-left, -top), char, font=face, fill=255)
            table += struct.pack("<IhhhhhI", ord(char), left, top, width, height,
                                 round(face.getlength(char)), head + len(bitmaps))
            bitmaps += glyph.tobytes()
        tables.append(table)
    (APP / "assets/font.bin").write_bytes(b"".join(tables) + bitmaps)


def bird():
    """The upstream bird on its own night background, cropped to a square."""
    image = Image.open(LOGO).convert("RGB")
    return image.crop((46, 46, 466, 466))


def write_logos():
    for name, size in [("logo_small", 48), ("logo_big", 192)]:
        image = bird().resize((size, size), Image.LANCZOS).convert("RGBA")
        (APP / f"assets/{name}.bin").write_bytes(image.tobytes("raw", "BGRA"))


def badge(image, right, bottom, size):
    draw = ImageDraw.Draw(image)
    face = font("Bold", size)
    width = face.getlength("PS4")
    box = (right - width - size, bottom - size * 1.5, right, bottom)
    draw.rounded_rectangle(box, radius=size * 0.35, fill=WHITE)
    draw.text(((box[0] + box[2]) / 2, (box[1] + box[3]) / 2), "PS4", font=face, fill=NIGHT,
              anchor="mm")


def write_console_art():
    icon = Image.open(LOGO).convert("RGB")
    badge(icon, 490, 490, 72)
    icon.save(APP / "icon0.png")

    back = Image.new("RGB", (1920, 1080), NIGHT)
    back.paste(bird().resize((520, 520), Image.LANCZOS), (1250, 250))
    back.save(APP / "pic1.png")


write_font()
write_logos()
write_console_art()
