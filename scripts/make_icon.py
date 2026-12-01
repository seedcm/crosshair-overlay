#!/usr/bin/env python3
"""Generate the Crosshair Overlay application icon (BMP small sizes + PNG 256)."""
import io
import struct
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
SIZE = 1024
CENTER = SIZE // 2
GREEN = (57, 255, 20, 255)
DARK = (14, 19, 25, 255)
BORDER = (62, 74, 89, 255)
BLACK = (0, 0, 0, 200)
ICON_SIZES = [16, 20, 24, 32, 40, 48, 64, 128, 256]


def capsule(draw, x1, y1, x2, y2, width, fill):
    radius = width // 2
    draw.line((x1, y1, x2, y2), fill=fill, width=width)
    for x, y in ((x1, y1), (x2, y2)):
        draw.ellipse((x - radius, y - radius, x + radius, y + radius), fill=fill)


def build_source_image():
    image = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)
    draw.rounded_rectangle(
        (34, 34, SIZE - 34, SIZE - 34),
        radius=216,
        fill=DARK,
        outline=BORDER,
        width=14,
    )
    draw.arc(
        (68, 68, SIZE - 68, SIZE - 68),
        start=198,
        end=342,
        fill=(95, 112, 132, 140),
        width=8,
    )

    glow = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
    glow_draw = ImageDraw.Draw(glow)
    arms = (
        ((CENTER - 336, CENTER), (CENTER - 94, CENTER)),
        ((CENTER + 94, CENTER), (CENTER + 336, CENTER)),
        ((CENTER, CENTER - 336), (CENTER, CENTER - 94)),
        ((CENTER, CENTER + 94), (CENTER, CENTER + 336)),
    )
    for start, end in arms:
        capsule(glow_draw, start[0], start[1], end[0], end[1], 58, (57, 255, 20, 170))
    glow = glow.filter(ImageFilter.GaussianBlur(46))
    image = Image.alpha_composite(image, glow)
    draw = ImageDraw.Draw(image)

    for start, end in arms:
        capsule(draw, start[0], start[1], end[0], end[1], 82, BLACK)
    for start, end in arms:
        capsule(draw, start[0], start[1], end[0], end[1], 54, GREEN)

    draw.ellipse((CENTER - 52, CENTER - 52, CENTER + 52, CENTER + 52), fill=BLACK)
    draw.ellipse((CENTER - 36, CENTER - 36, CENTER + 36, CENTER + 36), fill=GREEN)
    return image


def bmp_icon_payload(image):
    """Encode a straight-alpha RGBA image as a 32-bit ICO BMP payload."""
    width, height = image.size
    pixels = image.load()
    xor = bytearray()
    for y in range(height - 1, -1, -1):
        for x in range(width):
            red, green, blue, alpha = pixels[x, y]
            xor.extend((blue, green, red, alpha))

    mask_stride = ((width + 31) // 32) * 4
    mask = bytearray()
    for y in range(height - 1, -1, -1):
        row = bytearray(mask_stride)
        for x in range(width):
            if pixels[x, y][3] == 0:
                row[x // 8] |= 1 << (7 - (x % 8))
        mask.extend(row)

    header = struct.pack(
        "<IiiHHIIiiII",
        40,             # biSize
        width,          # biWidth
        height * 2,     # biHeight: XOR + AND masks
        1,              # biPlanes
        32,             # biBitCount
        0,              # biCompression (BI_RGB)
        len(xor) + len(mask),
        0,
        0,
        0,
        0,
    )
    return header + xor + mask


def png_icon_payload(image):
    buffer = io.BytesIO()
    image.save(buffer, format="PNG", optimize=True)
    return buffer.getvalue()


def write_ico(path, source):
    entries = []
    payloads = []
    offset = 6 + len(ICON_SIZES) * 16
    for size in ICON_SIZES:
        resized = source.resize((size, size), Image.Resampling.LANCZOS)
        payload = png_icon_payload(resized) if size == 256 else bmp_icon_payload(resized)
        dimension = 0 if size == 256 else size
        entries.append((dimension, dimension, 0, 0, 1, 32, len(payload), offset))
        payloads.append(payload)
        offset += len(payload)

    with path.open("wb") as stream:
        stream.write(struct.pack("<HHH", 0, 1, len(entries)))
        for entry in entries:
            stream.write(struct.pack("<BBBBHHII", *entry))
        for payload in payloads:
            stream.write(payload)


source = build_source_image()
write_ico(ROOT / "app.ico", source)
print("Wrote", ROOT / "app.ico")
