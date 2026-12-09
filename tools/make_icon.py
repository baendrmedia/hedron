#!/usr/bin/env python3
"""Draws Resources/icon.png (1024 px): the Hedron gem glowing amber on a dark CRT tile.
Run again after changing it:  python3 tools/make_icon.py"""
import pathlib
from PIL import Image, ImageDraw, ImageFilter, ImageChops

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "Resources" / "icon.png"
S = 1024
AMBER = (255, 176, 0)
HOT = (255, 106, 26)
CORE = (255, 236, 200)

# --- the tile: a rounded square on the macOS icon grid, tube-black with a faint warm centre
inset, radius = 100, 185
mask = Image.new("L", (S, S), 0)
ImageDraw.Draw(mask).rounded_rectangle([inset, inset, S - inset, S - inset], radius, fill=255)

tile = Image.new("RGBA", (S, S), (10, 7, 4, 255))
warm = Image.new("RGBA", (S, S), (0, 0, 0, 0))
ImageDraw.Draw(warm).ellipse([180, 170, 844, 860], fill=(60, 30, 8, 255))
tile = Image.alpha_composite(tile, warm.filter(ImageFilter.GaussianBlur(140)))

# --- the gem: the same mark as the logo, a diamond with a line across its middle
top, right, bottom, left = (512, 236), (772, 512), (512, 788), (252, 512)
lines = [
    [left, top, right, bottom, left, top],   # wrap past the start so every corner is a clean joint
    [left, right],
]

def draw_gem(width, colour):
    layer = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    for pts in lines:
        d.line(pts, fill=colour, width=width, joint="curve")
    return layer

halo_wide = draw_gem(70, HOT + (255,)).filter(ImageFilter.GaussianBlur(60))
halo = draw_gem(44, AMBER + (255,)).filter(ImageFilter.GaussianBlur(22))
body = draw_gem(30, AMBER + (255,))
core = draw_gem(12, CORE + (255,))

art = tile
for layer, alpha in ((halo_wide, 0.75), (halo, 0.9), (body, 1.0), (core, 1.0)):
    a = layer.getchannel("A").point(lambda v: int(v * alpha))
    layer.putalpha(a)
    art = Image.alpha_composite(art, layer)

# --- scanlines and a vignette, like the app
scan = Image.new("RGBA", (S, S), (0, 0, 0, 0))
sd = ImageDraw.Draw(scan)
for y in range(0, S, 7):
    sd.rectangle([0, y + 4, S, y + 6], fill=(0, 0, 0, 55))
art = Image.alpha_composite(art, scan)
vig = Image.new("L", (S, S), 0)
ImageDraw.Draw(vig).ellipse([60, 60, S - 60, S - 60], fill=255)
vig = vig.filter(ImageFilter.GaussianBlur(160))
dark = Image.new("RGBA", (S, S), (0, 0, 0, 190))
dark.putalpha(ImageChops.invert(vig).point(lambda v: int(v * 0.75)))
art = Image.alpha_composite(art, dark)

# --- a thin glowing bezel just inside the edge
bezel = Image.new("RGBA", (S, S), (0, 0, 0, 0))
ImageDraw.Draw(bezel).rounded_rectangle([inset + 14, inset + 14, S - inset - 14, S - inset - 14], radius - 14,
                                        outline=AMBER + (150,), width=5)
art = Image.alpha_composite(art, bezel.filter(ImageFilter.GaussianBlur(2)))

out = Image.new("RGBA", (S, S), (0, 0, 0, 0))
out.paste(art, (0, 0), mask)

# soft drop shadow under the tile, as macOS icons have
shadow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
shadow.paste((0, 0, 0, 120), (0, 0), mask.filter(ImageFilter.GaussianBlur(20)))
shadow = ImageChops.offset(shadow, 0, 12)
final = Image.alpha_composite(shadow, out)
OUT.parent.mkdir(parents=True, exist_ok=True)
final.save(OUT)
print("wrote", OUT.relative_to(ROOT))
