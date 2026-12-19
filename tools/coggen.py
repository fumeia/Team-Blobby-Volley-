#!/usr/bin/env python3
"""data/gfx/zahnrad.bmp: the cog button (settings behind it), drawn like the game font's letters: one brush
stroke round a cog with its hole, slanted like the letters, shaded like them as a tube lit from the top left (a
bright edge and highlight, dark towards the bottom right), in two blended saturated colours (green into pink, like
the font's B). 26 x 26, black is transparent."""
import math
import sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

S, K = 26, 8          # drawn 8 times as big, then scaled down
W = S * K
c = W / 2
mask = Image.new("L", (W, W), 0)
d = ImageDraw.Draw(mask)

# the cog's outline: 6 teeth, each a trapezoid on the rim
teeth, rOut, rIn = 6, 11.6 * K, 7.8 * K
pts = []
for t in range(teeth):
    a0 = 2 * math.pi * t / teeth
    for da, r in ((-0.32, rIn), (-0.16, rOut), (0.16, rOut), (0.32, rIn)):
        a = a0 + da * 2 * math.pi / teeth * 1.6
        pts.append((c + math.cos(a) * r, c + math.sin(a) * r))
pts.append(pts[0])
stroke = int(3.4 * K)
d.line(pts, fill=255, width=stroke, joint="curve")
rh = 2.9 * K
d.ellipse([c - rh, c - rh, c + rh, c + rh], outline=255, width=int(2.9 * K))

# slanted like the letters (the top leans right)
mask = mask.transform((W, W), Image.AFFINE, (1, 0.18, -0.18 * c, 0, 1, 0), resample=Image.BICUBIC)

# depth, as the letters have it: the stroke is a tube lit from the top left, a bright edge there, its colour in
# the middle, dark towards the bottom right, a highlight on top
m = np.asarray(mask, dtype=np.float32) / 255
h = np.asarray(mask.filter(ImageFilter.GaussianBlur(1.0 * K)), dtype=np.float32) / 255
gy, gx = np.gradient(h)
nx, ny, nz = -gx * K * 4, -gy * K * 4, np.ones_like(h)
n = np.sqrt(nx * nx + ny * ny + nz * nz)
nx, ny, nz = nx / n, ny / n, nz / n
lx, ly, lz = -0.55, -0.55, 0.63                     # the light: top left, from the front
diffuse = np.clip(nx * lx + ny * ly + nz * lz, 0, 1)
# the half vector to the viewer (0, 0, 1)
hx, hy, hz = lx, ly, lz + 1
hn = math.sqrt(hx * hx + hy * hy + hz * hz)
spec = np.clip((nx * hx + ny * hy + nz * hz) / hn, 0, 1) ** 24

# two saturated colours blended along it, as in the font's B: green top right, pink bottom left
yy, xx = np.mgrid[0:W, 0:W].astype(np.float32)
t = np.clip((xx - yy + W) / (2 * W) * 1.7 - 0.35, 0, 1)[..., None]
green, pink = np.array([25, 240, 30], np.float32), np.array([235, 35, 225], np.float32)
base = pink + (green - pink) * t
rgb = base * (0.25 + 0.95 * diffuse[..., None]) + 255 * 0.75 * spec[..., None]
rgb = np.clip(rgb, 0, 255) * m[..., None]           # premultiplied: the edges go dark, as the letters' do

big = Image.fromarray(rgb.astype(np.uint8), "RGB").filter(ImageFilter.GaussianBlur(0.35 * K))
out = big.resize((S, S), Image.LANCZOS)
cov = mask.filter(ImageFilter.GaussianBlur(0.35 * K)).resize((S, S), Image.LANCZOS)
px = out.load()
for y in range(S):
    for x in range(S):
        if cov.getpixel((x, y)) < 30:
            px[x, y] = (0, 0, 0)                     # black is transparent
        else:
            px[x, y] = tuple(max(1, v) for v in px[x, y])
out.save(sys.argv[1] if len(sys.argv) > 1 else "data/gfx/zahnrad.bmp")
