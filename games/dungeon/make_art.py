#!/usr/bin/env python3
"""Menu art. make_art.py COVER TITLE_FRAME OUT_DIR

COVER: the US box, 512 px wide (libretro-thumbnails, Sega CD, "Dungeon Explorer (USA)").
TITLE_FRAME: a 320x224 shot of the title from the PC test build (frame 1000).
Writes icon.png (48x48, the cover's square with the logo, the Beast and the Ninja) and
banner.png (256x128, the title screen's gold logo cut out, with an outline, depth and a shadow)."""
import sys
import numpy as np
from PIL import Image, ImageFilter
from scipy import ndimage as nd

cover, frame, out = sys.argv[1:4]

c = Image.open(cover).convert("RGB").crop((92, 0, 512, 420))
c.resize((48, 48), Image.LANCZOS).filter(ImageFilter.UnsharpMask(0.7, 80, 0)).save(f"{out}/icon.png")

# Logo: the gold pixels, the wall and its shadow are grey.
a = np.asarray(Image.open(frame).convert("RGB")).astype(int)[:172]
mask = a[..., 0] - a[..., 2] > 40
lab, n = nd.label(mask, np.ones((3, 3)))
size = np.bincount(lab.ravel()); mask &= size[lab] > 12
mask = nd.binary_closing(np.pad(mask, 4), iterations=1)[4:-4, 4:-4]
ys, xs = np.nonzero(mask); box = (xs.min(), ys.min(), xs.max() + 1, ys.max() + 1)
face = Image.fromarray(a.astype("uint8")).crop(box); solid = Image.fromarray((mask * 255).astype("uint8")).crop(box)

# Drawn at 4x: an outline, a side running down and right, the face, a shadow.
S, W, H = 4, 1024, 512
k = min(112 * S / face.height, 236 * S / face.width)
size = (round(face.width * k), round(face.height * k))
face = face.resize(size, Image.LANCZOS).convert("RGBA")
solid = solid.resize(size, Image.LANCZOS).filter(ImageFilter.GaussianBlur(1.6)).point(lambda v: max(0, min(255, (v - 95) * 4)))
face.putalpha(solid)
x, y, depth = (W - size[0]) // 2 - 6, (H - size[1]) // 2 - 8, 14
canvas = Image.new("RGBA", (W, H))
shadow = Image.new("L", (W, H)); shadow.paste(solid.point(lambda v: v * 170 // 255), (x + depth + 6, y + depth + 8))
canvas.putalpha(shadow.filter(ImageFilter.GaussianBlur(8)))
fat = Image.new("L", (size[0] + 16, size[1] + 16)); fat.paste(solid, (8, 8)); fat = fat.filter(ImageFilter.MaxFilter(9))
for d in range(depth, -1, -1):
    canvas.paste(Image.new("RGBA", fat.size, (34, 18, 8, 255)), (x + d - 8, y + d - 8), fat)
for d in range(depth, 0, -1):
    t = 1 - d / depth
    canvas.paste(Image.new("RGBA", size, (int(84 + 50 * t), int(48 + 36 * t), int(14 + 12 * t), 255)), (x + d, y + d), solid)
canvas.alpha_composite(face, (x, y))
canvas.resize((256, 128), Image.LANCZOS).save(f"{out}/banner.png")
