"""Turns assets/logo.png into assets/launcher.ico (rounded corners, 16..256 px).
Run: python assets/make_icon.py   (needs Pillow)"""
import os
from PIL import Image, ImageDraw

here = os.path.dirname(os.path.abspath(__file__))
src = Image.open(os.path.join(here, "logo.png")).convert("RGBA")

def rounded(size, ss=4):
    big = src.resize((size * ss, size * ss), Image.LANCZOS)
    mask = Image.new("L", big.size, 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, big.width - 1, big.height - 1], radius=big.width * 0.2, fill=255)
    out = Image.new("RGBA", big.size, (0, 0, 0, 0))
    out.paste(big, (0, 0), mask)
    return out.resize((size, size), Image.LANCZOS)

rounded(256).save(os.path.join(here, "launcher.ico"),
                  sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
print("wrote launcher.ico")
