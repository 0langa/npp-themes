"""Draws the logo: a window with lines of code, half in a dark theme and half in a light one. Needs Pillow."""

import math
from pathlib import Path

from PIL import Image, ImageChops, ImageColor, ImageDraw

ROOT = Path(__file__).resolve().parent.parent
SIZES = [16, 20, 24, 28, 32, 36, 40, 48, 56, 64, 96, 256]
FRAME = ["#ff6fae", "#c084fc", "#6f9bff", "#38d0c0", "#ffc55c"]  # around the window, from the right clockwise
DARK, LIGHT = "#1f1d33", "#f6f2ff"
# Length of a line, its color in the dark half and in the light half.
LINES = [(0.7, "#ff7eb6", "#e0337c"), (1.0, "#82aaff", "#2f6bff"), (0.6, "#7ee2a8", "#0f9d58")]


def wheel(size: int) -> Image.Image:
    """The colors of the frame, turning around the middle."""
    colors = [ImageColor.getrgb(color) for color in FRAME]
    middle = (size - 1) / 2
    image = Image.new("RGB", (size, size))
    pixels = image.load()
    for y in range(size):
        for x in range(size):
            place = (math.atan2(y - middle, x - middle) / math.tau + 0.1) % 1 * len(colors)
            first, second = colors[int(place)], colors[(int(place) + 1) % len(colors)]
            part = place % 1
            pixels[x, y] = tuple(round(a + (b - a) * part) for a, b in zip(first, second))
    return image


WHEEL = wheel(256)


def draw(size: int) -> Image.Image:
    # Frame, lines and gaps are whole pixels, so that small icons stay sharp.
    frame = 1 if size < 24 else round(size * 0.1)
    inside = size - 2 * frame
    line = 3 if size == 24 else 2 * max(1, round(size * 0.0575))
    gap = math.ceil((inside - 3 * line) / 4)
    margin = (inside - 3 * line - 2 * gap) // 2
    width = inside - 2 * margin

    detail = max(4, 1024 // size)  # drawn larger, then scaled down for smooth edges
    full = size * detail
    corner = full * 0.26

    def shape(paint) -> Image.Image:
        mask = Image.new("L", (full, full))
        paint(ImageDraw.Draw(mask))
        return mask

    def block(left: float, top: float, right: float, bottom: float, radius: float) -> Image.Image:
        box = (left * detail, top * detail, right * detail - 1, bottom * detail - 1)
        return shape(lambda pen: pen.rounded_rectangle(box, radius, fill=255))

    light = shape(lambda pen: pen.polygon(((full, 0), (full, full), (0, full)), fill=255))
    window = block(frame, frame, size - frame, size - frame, corner - frame * detail)
    picture = WHEEL.resize((full, full), Image.Resampling.BICUBIC)
    picture.paste(DARK, mask=window)
    picture.paste(LIGHT, mask=ImageChops.darker(window, light))
    for number, (length, on_dark, on_light) in enumerate(LINES):
        left = frame + margin
        top = left + number * (line + gap)
        code = block(left, top, left + round(width * length), top + line, line * detail / 2)
        picture.paste(on_dark, mask=code)
        picture.paste(on_light, mask=ImageChops.darker(code, light))
    picture.putalpha(block(0, 0, size, size, corner))
    # Colors count as much as they cover, otherwise the outer edge would be dark.
    return picture.convert("RGBa").resize((size, size), Image.Resampling.BOX).convert("RGBA")


images = [draw(size) for size in SIZES]
images[-1].save(ROOT / "src" / "ui" / "logo.ico", sizes=[(size, size) for size in SIZES], append_images=images[:-1])
images[-1].save(ROOT / "docs" / "images" / "logo.png", optimize=True)
