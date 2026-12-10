"""Builds the VJJJJ logo assets from the owner's logo (white fill, black lines, transparent outside).

Outputs (repo):
  assets/logo/logo.png        - 1024 px master, trimmed and centred on a transparent square
  src/shell/dev/logo.png      - 512 px copy embedded in the executable (splash, About)
  src/shell/dev/vjjjj.ico     - app icon: the logo on a dark rounded square, 16-256 px
"""
import os
import sys
from PIL import Image, ImageDraw

src = sys.argv[1]
repo = r'Z:\VJJJJ'
here = os.path.dirname(os.path.abspath(__file__))
img = Image.open(src).convert('RGBA')
box = img.getchannel('A').point(lambda v: 255 if v > 8 else 0).getbbox()
img = img.crop(box)
w, h = img.size
side = int(max(w, h) * 1.04)
sq = Image.new('RGBA', (side, side), (0, 0, 0, 0))
sq.paste(img, ((side - w) // 2, (side - h) // 2))


def logo(size):
    return sq.resize((size, size), Image.LANCZOS)


os.makedirs(os.path.join(repo, 'assets', 'logo'), exist_ok=True)
logo(1024).save(os.path.join(repo, 'assets', 'logo', 'logo.png'))
logo(512).save(os.path.join(repo, 'src', 'shell', 'dev', 'logo.png'))


def icon(size):
    s = size * 4  # draw large, then downsample
    bg = Image.new('RGBA', (s, s), (0, 0, 0, 0))
    ImageDraw.Draw(bg).rounded_rectangle([0, 0, s - 1, s - 1], radius=int(s * 0.2), fill=(22, 16, 34, 255))
    inner = int(s * 0.9)
    bg.alpha_composite(logo(inner), ((s - inner) // 2, (s - inner) // 2))
    return bg.resize((size, size), Image.LANCZOS)


sizes = [16, 24, 32, 48, 64, 128, 256]
big = icon(256)
big.save(os.path.join(repo, 'src', 'shell', 'dev', 'vjjjj.ico'), sizes=[(s, s) for s in sizes],
         append_images=[icon(s) for s in sizes[:-1]])
sheet = Image.new('RGBA', (256 + 48 + 32 + 16 + 40, 256), (240, 240, 240, 255))
x = 0
for s in (256, 48, 32, 16):
    sheet.alpha_composite(icon(s), (x, 0))
    x += s + 10
sheet.save(os.path.join(here, 'icon_preview.png'))
print('ok', box, side)
