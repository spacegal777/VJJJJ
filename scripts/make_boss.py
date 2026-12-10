"""Builds the Beat Barrage boss sprite from the owner's drawing (white fill, black lines,
transparent outside) as pixel art: a small grid of hard pixels, scaled up with nearest-neighbour so
the GUI's linear sampling keeps the blocky look.

usage: python scripts/make_boss.py [source] [grid]
  source  default assets/enemy/boss_source.webp
  grid    sprite resolution in pixels (default 128)
Output: src/shell/dev/boss.png (embedded in the executable as RCDATA "BOSS").
Developer tool only (Python + Pillow), not a build dependency.
"""
import os
import sys
from PIL import Image, ImageChops, ImageFilter

repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
src = sys.argv[1] if len(sys.argv) > 1 else os.path.join(repo, 'assets', 'enemy', 'boss_source.webp')
grid = int(sys.argv[2]) if len(sys.argv) > 2 else 128
UPSCALE = 4

img = Image.open(src).convert('RGBA')
alpha = img.getchannel('A')
img = img.crop(alpha.point(lambda v: 255 if v > 8 else 0).getbbox())
w, h = img.size
side = int(max(w, h) * 1.06)
sq = Image.new('RGBA', (side, side), (0, 0, 0, 0))
sq.paste(img, ((side - w) // 2, (side - h) // 2))

alpha = sq.getchannel('A')
lum = sq.convert('L')
fill = alpha.point(lambda v: 255 if v > 128 else 0)
# dark pixels that are part of the drawing = lines
lines = ImageChops.multiply(fill, lum.point(lambda v: 255 if v < 128 else 0))
# thicken lines so that each one survives as about one sprite pixel
cell = side / grid
k = max(3, int(cell * 0.4) | 1)
lines = lines.filter(ImageFilter.MaxFilter(k))
fill = fill.filter(ImageFilter.MaxFilter(3))

fill_s = fill.resize((grid, grid), Image.BOX)
line_s = lines.resize((grid, grid), Image.BOX)
out = Image.new('RGBA', (grid, grid), (0, 0, 0, 0))
px = out.load()
fp, lp = fill_s.load(), line_s.load()
for y in range(grid):
    for x in range(grid):
        if fp[x, y] <= 127:
            continue
        # outer contour: a filled pixel next to an empty one is drawn as line, like the drawing
        edge = any(not (0 <= x + dx < grid and 0 <= y + dy < grid) or fp[x + dx, y + dy] <= 127
                   for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)))
        px[x, y] = (12, 8, 20, 255) if edge or lp[x, y] > 90 else (255, 255, 255, 255)
# a light ring just outside the dark contour, so the silhouette reads on a dark playfield
ring = []
for y in range(grid):
    for x in range(grid):
        if px[x, y][3]:
            continue
        if any(0 <= x + dx < grid and 0 <= y + dy < grid and px[x + dx, y + dy][3] and px[x + dx, y + dy][0] < 128
               for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))):
            ring.append((x, y))
for x, y in ring:
    px[x, y] = (205, 170, 255, 255)
out = out.resize((grid * UPSCALE, grid * UPSCALE), Image.NEAREST)
dst = os.path.join(repo, 'src', 'shell', 'dev', 'boss.png')
out.save(dst)
print('wrote', dst, out.size)
