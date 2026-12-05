"""Draws the launcher mark (same shapes as launcher/logo.hpp) into assets/launcher.ico and logo-preview.png.
Run: python assets/make_icon.py   (needs Pillow)"""
import math, os
from PIL import Image, ImageDraw

ACCENT, ACCENT2 = (255, 122, 26), (255, 92, 122)   # theme.hpp kAccent / kAccent2

def mark(size, ss=4):
    n = size * ss
    grad = Image.new("RGB", (n, n))
    px = grad.load()
    for y in range(n):
        for x in range(n):
            t = (x + y) / (2.0 * (n - 1))             # 45 degree gradient
            px[x, y] = tuple(round(a + (b - a) * t) for a, b in zip(ACCENT, ACCENT2))
    mask = Image.new("L", (n, n), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, n - 1, n - 1], radius=n * 0.28, fill=255)
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    img.paste(grad, (0, 0), mask)
    d = ImageDraw.Draw(img)
    cx = cy = n / 2.0
    r, w = n * 0.15, n * 0.12
    def arc(ccx, ccy, start, sweep):
        steps = 240
        for i in range(steps + 1):
            a = math.radians(start + sweep * i / steps)
            x, y = ccx + r * math.cos(a), ccy + r * math.sin(a)   # y grows downward, angles clockwise, as in GDI+
            d.ellipse([x - w / 2, y - w / 2, x + w / 2, y + w / 2], fill=(255, 255, 255, 255))
    arc(cx, cy - r, 335.0, -245.0)
    arc(cx, cy + r, 270.0, 245.0)
    return img.resize((size, size), Image.LANCZOS)

here = os.path.dirname(os.path.abspath(__file__))
big = mark(256)
big.save(os.path.join(here, "launcher.ico"), sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
canvas = Image.new("RGBA", (360, 200), (12, 12, 16, 255))
canvas.alpha_composite(mark(160), (100, 20))
canvas.save(os.path.join(here, "logo-preview.png"))
print("wrote launcher.ico and logo-preview.png")
