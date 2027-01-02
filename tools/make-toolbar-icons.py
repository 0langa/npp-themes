"""Draws the toolbar icons in src/plugin: a circle, half of it filled. Needs Pillow."""

from pathlib import Path

from PIL import Image, ImageDraw

TARGET = Path(__file__).resolve().parent.parent / "src" / "plugin"
SIZES = [16, 20, 24, 28, 32, 40, 48, 64]
DETAIL = 8  # drawn larger, then scaled down for smooth edges


def draw(size: int, line: str, fill: str) -> Image.Image:
    full = size * DETAIL
    image = Image.new("RGBA", (full, full))
    pen = ImageDraw.Draw(image)
    margin = full * 0.11
    width = max(DETAIL, round(full * 0.075))
    box = (margin, margin, full - margin, full - margin)
    inner = margin + width * 1.9
    pen.pieslice((inner, inner, full - inner, full - inner), -90, 90, fill=fill)
    pen.ellipse(box, outline=line, width=width)
    return image.resize((size, size), Image.Resampling.LANCZOS)


def save(name: str, line: str, fill: str) -> None:
    images = [draw(size, line, fill) for size in SIZES]
    images[-1].save(TARGET / name, sizes=[(size, size) for size in SIZES], append_images=images[:-1])


save("toolbar-light.ico", "#3B3B3B", "#0F6CBD")
save("toolbar-dark.ico", "#E6E6E6", "#5EB4F5")

# For the classic toolbar, which knows no transparency: gray stands for it.
classic = Image.new("RGB", (16, 16), "#C0C0C0")
picture = draw(16, "#303030", "#0F6CBD")
classic.paste(picture, mask=picture.getchannel("A").point(lambda a: 255 if a > 110 else 0))
classic.save(TARGET / "toolbar.bmp")
