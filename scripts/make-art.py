# Pictures for the package:
#   sce_sys/icon0.png   512x512 RGBA app icon  ("Orbis XEMU")
#   sce_sys/pic1.png    1920x1080 PS4 home screen background
# Works in Git Bash (Windows python: `py scripts/make-art.py`) and in Linux (`python3 scripts/make-art.py`).
# Needs Pillow. The finished PNGs are committed, so this only runs when you want to change the art.
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent / "sce_sys"
GREEN = (16, 124, 16)
LIGHT = (120, 220, 90)
WHITE = (236, 255, 232)
BG = (8, 12, 8)

FONTS_BOLD = ("segoeuib.ttf", "arialbd.ttf", "DejaVuSans-Bold.ttf",
              "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf")
FONTS_REG = ("segoeui.ttf", "arial.ttf", "DejaVuSans.ttf",
             "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf")


def font(size, bold=True):
    for name in (FONTS_BOLD if bold else FONTS_REG):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def backdrop(w, h):
    img = Image.new("RGB", (w, h), BG)
    glow = Image.new("RGB", (w, h), (0, 0, 0))
    d = ImageDraw.Draw(glow)
    r = int(min(w, h) * 0.42)
    cx, cy = w // 2, h // 2
    d.ellipse((cx - r, cy - r, cx + r, cy + r), outline=GREEN, width=max(6, r // 10))
    glow = glow.filter(ImageFilter.GaussianBlur(r // 6))
    img = Image.blend(img, glow, 0.9)
    d = ImageDraw.Draw(img)
    d.ellipse((cx - r, cy - r, cx + r, cy + r), outline=LIGHT, width=max(3, r // 40))
    return img


def centered(d, xy, text, f, fill):
    x0, y0, x1, y1 = d.textbbox((0, 0), text, font=f)
    d.text((xy[0] - (x1 - x0) / 2 - x0, xy[1] - (y1 - y0) / 2 - y0), text, font=f, fill=fill)


def fit(d, text, max_w, start, bold=True):
    size = start
    while size > 10:
        f = font(size, bold)
        x0, _, x1, _ = d.textbbox((0, 0), text, font=f)
        if x1 - x0 <= max_w:
            return f
        size -= 4
    return font(10, bold)


icon = backdrop(512, 512)
d = ImageDraw.Draw(icon)
centered(d, (256, 205), "ORBIS", fit(d, "ORBIS", 300, 70), LIGHT)
centered(d, (256, 285), "XEMU", fit(d, "XEMU", 330, 130), WHITE)
centered(d, (256, 372), "Xbox for PS4", fit(d, "Xbox for PS4", 260, 38, False), LIGHT)
# the PS4 shell wants an alpha channel like every other homebrew icon
icon.convert("RGBA").save(ROOT / "icon0.png", optimize=True)

pic = backdrop(1920, 1080)
d = ImageDraw.Draw(pic)
centered(d, (960, 420), "ORBIS", font(130), LIGHT)
centered(d, (960, 580), "XEMU", font(260), WHITE)
centered(d, (960, 760), "ORIGINAL XBOX EMULATOR FOR PS4", font(54, bold=False), LIGHT)
pic.save(ROOT / "pic1.png", optimize=True)
print("sce_sys/icon0.png, sce_sys/pic1.png")
