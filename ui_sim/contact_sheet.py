#!/usr/bin/env python3
"""Tile ui_sim frames into one image: contact_sheet.py out.png frame_0000.png frame_0001.png ..."""
import sys
from PIL import Image, ImageDraw

out, frames = sys.argv[1], sys.argv[2:]
cols = 8
scale = 0.5
imgs = [Image.open(f) for f in frames]
w, h = int(imgs[0].width * scale), int(imgs[0].height * scale)
rows = (len(imgs) + cols - 1) // cols
sheet = Image.new("RGB", (cols * w, rows * (h + 12)), "white")
draw = ImageDraw.Draw(sheet)
for i, (name, im) in enumerate(zip(frames, imgs)):
    x, y = (i % cols) * w, (i // cols) * (h + 12)
    sheet.paste(im.resize((w, h)), (x, y + 12))
    draw.text((x + 2, y), name.rsplit("_", 1)[-1].split(".")[0], fill="black")
sheet.save(out)
print(f"contact sheet: {out} ({len(imgs)} frames)")
