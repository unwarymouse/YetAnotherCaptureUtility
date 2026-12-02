# SPDX-License-Identifier: GPL-2.0-or-later
# Draws the program's icon, src/app/yavcu.ico (built into yavcu.exe as IDI_ICON1 by src/app/yavcu.rc.in), and a preview sheet.
#
#   python tools/icon/make_icon.py [preview.png]
#
# The design: a rounded square in a violet-to-cyan gradient with faint scanlines (the old consoles a capture card shows), a
# camera viewfinder's four corner brackets (capture), and a play triangle with two fading copies behind it (the made frames of
# frame generation). Each size is drawn on its own at 8 times its size and scaled down, with less detail the smaller it is, so
# the 16 px icon stays a clear triangle on the gradient. 256 px is stored as PNG, the others as 32-bit bitmaps (what every
# Windows version and rc.exe take).
import io
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter

SIZES = [16, 20, 24, 32, 40, 48, 64, 96, 128, 256]
SUPER = 8

TOP_LEFT = np.array([0x4C, 0x1D, 0x95], dtype=np.float32)  # deep violet
MIDDLE = np.array([0x7C, 0x3A, 0xED], dtype=np.float32)  # violet
BOTTOM_RIGHT = np.array([0x06, 0xB6, 0xD4], dtype=np.float32)  # cyan
GHOST = (0xA5, 0xF3, 0xFC)  # light cyan


def gradient(n):
    y, x = np.mgrid[0:n, 0:n].astype(np.float32) / max(1, n - 1)
    t = np.clip((x * 0.5 + y * 0.5), 0.0, 1.0)[..., None]
    mid = 0.4
    first = TOP_LEFT + (MIDDLE - TOP_LEFT) * np.clip(t / mid, 0.0, 1.0)
    rgb = np.where(t < mid, first, MIDDLE + (BOTTOM_RIGHT - MIDDLE) * np.clip((t - mid) / (1.0 - mid), 0.0, 1.0))
    # A soft light from the top left, for depth.
    d = np.sqrt((x - 0.25) ** 2 + (y - 0.2) ** 2)
    rgb = rgb + (np.clip(1.0 - d / 0.7, 0.0, 1.0) ** 2)[..., None] * 30.0
    alpha = np.full((n, n, 1), 255.0, dtype=np.float32)
    return Image.fromarray(np.clip(np.concatenate([rgb, alpha], axis=2), 0, 255).astype(np.uint8), "RGBA")


def triangle(cx, cy, h):
    w = h * 0.92
    return [(cx - w * 0.42, cy - h / 2), (cx - w * 0.42, cy + h / 2), (cx + w * 0.58, cy)]


def rounded_mask(n, inset, radius):
    mask = Image.new("L", (n, n), 0)
    ImageDraw.Draw(mask).rounded_rectangle([inset, inset, n - 1 - inset, n - 1 - inset], radius=radius, fill=255)
    return mask


def draw(size):
    n = size * SUPER
    u = n  # one unit of the design is the whole icon
    detail = 3 if size >= 48 else 2 if size >= 28 else 1 if size >= 20 else 0

    inset = round(u * (0.04 if size >= 32 else 0.0))
    radius = round(u * (0.22 if size >= 32 else 0.2))
    shape = rounded_mask(n, inset, radius)
    icon = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    icon.paste(gradient(n), (0, 0), shape)

    if detail >= 3:
        # Scanlines, faint.
        lines = Image.new("RGBA", (n, n), (0, 0, 0, 0))
        ld = ImageDraw.Draw(lines)
        step = max(SUPER * 2, round(u * 0.035))
        for y in range(0, n, step):
            ld.rectangle([0, y, n, y + step // 3], fill=(0, 0, 0, 20))
        icon.alpha_composite(Image.composite(lines, Image.new("RGBA", (n, n), (0, 0, 0, 0)), shape))
        # A thin light edge.
        edge = Image.new("RGBA", (n, n), (0, 0, 0, 0))
        ImageDraw.Draw(edge).rounded_rectangle([inset, inset, n - 1 - inset, n - 1 - inset], radius=radius,
                                               outline=(255, 255, 255, 70), width=max(SUPER, round(u * 0.012)))
        icon.alpha_composite(edge)

    white = (255, 255, 255, 255)
    if detail >= 1:
        # The viewfinder's corner brackets.
        d = ImageDraw.Draw(icon)
        a, b = u * 0.19, u * 0.81
        length = u * (0.17 if detail >= 2 else 0.2)
        width = round(u * (0.05 if detail >= 3 else 0.065 if detail == 2 else 0.085))
        for (x, y, sx, sy) in [(a, a, 1, 1), (b, a, -1, 1), (a, b, 1, -1), (b, b, -1, -1)]:
            d.line([(x, y + sy * length), (x, y), (x + sx * length, y)], fill=white, width=width, joint="curve")
            r = width / 2
            for px, py in [(x, y + sy * length), (x + sx * length, y)]:
                d.ellipse([px - r, py - r, px + r, py + r], fill=white)

    cx, cy = u * (0.56 if detail >= 2 else 0.54 if detail == 1 else 0.53), u * 0.5
    h = u * (0.34 if detail >= 2 else 0.4 if detail == 1 else 0.52)
    if detail >= 2:
        # The made frames: two fading copies behind the triangle.
        ghosts = Image.new("RGBA", (n, n), (0, 0, 0, 0))
        gd = ImageDraw.Draw(ghosts)
        copies = [(0.16, 60), (0.08, 130)] if detail >= 3 else [(0.09, 120)]
        for offset, alpha in copies:
            gd.polygon(triangle(cx - u * offset, cy, h), fill=GHOST + (alpha,))
        icon.alpha_composite(ghosts)
    if detail >= 3:
        # A soft glow under the triangle.
        glow = Image.new("RGBA", (n, n), (0, 0, 0, 0))
        ImageDraw.Draw(glow).polygon(triangle(cx, cy, h * 1.05), fill=(255, 255, 255, 150))
        icon.alpha_composite(glow.filter(ImageFilter.GaussianBlur(u * 0.045)))
    ImageDraw.Draw(icon).polygon(triangle(cx, cy, h), fill=white)

    # Nothing outside the rounded square (the glow and the brackets' ends).
    icon.putalpha(ImageChops.multiply(icon.getchannel("A"), shape))
    return icon.resize((size, size), Image.LANCZOS)


def bmp_entry(img):
    """A 32-bit BGRA DIB for an ICO entry: BITMAPINFOHEADER (height doubled), bottom-up rows, then the 1-bit AND mask."""
    w, h = img.size
    px = np.asarray(img.convert("RGBA"), dtype=np.uint8)
    bgra = px[::-1, :, [2, 1, 0, 3]].tobytes()
    mask_row = ((w + 31) // 32) * 4
    and_mask = bytes(mask_row * h)  # all 0: the alpha channel decides
    header = struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, 32, 0, len(bgra) + len(and_mask), 0, 0, 0, 0)
    return header + bgra + and_mask


def png_entry(img):
    out = io.BytesIO()
    img.save(out, "PNG", optimize=True)
    return out.getvalue()


def write_ico(path, images):
    entries = [(img, png_entry(img) if img.size[0] >= 256 else bmp_entry(img)) for img in images]
    offset = 6 + 16 * len(entries)
    out = bytearray(struct.pack("<HHH", 0, 1, len(entries)))
    for img, data in entries:
        w, h = img.size
        out += struct.pack("<BBBBHHII", w % 256, h % 256, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    for _, data in entries:
        out += data
    Path(path).write_bytes(bytes(out))


def main():
    root = Path(__file__).resolve().parents[2]
    images = [draw(s) for s in SIZES]
    write_ico(root / "src" / "app" / "yavcu.ico", images)
    if len(sys.argv) > 1:
        # Each size at its own size, on a light and a dark strip, then the 256 px one.
        pad = 12
        width = sum(s for s in SIZES[:-1]) + pad * len(SIZES)
        sheet = Image.new("RGBA", (max(width, 256 + 2 * pad) , 2 * (128 + 2 * pad) + 256 + 2 * pad), (255, 255, 255, 255))
        ImageDraw.Draw(sheet).rectangle([0, 128 + 2 * pad, sheet.width, 2 * (128 + 2 * pad)], fill=(32, 32, 32, 255))
        for row in range(2):
            x = pad
            for img in images[:-1]:
                sheet.alpha_composite(img, (x, row * (128 + 2 * pad) + pad))
                x += img.size[0] + pad
        sheet.alpha_composite(images[-1], (pad, 2 * (128 + 2 * pad) + pad))
        sheet.save(sys.argv[1])


if __name__ == "__main__":
    main()
