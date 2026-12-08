import sys
from pathlib import Path
from PIL import Image, ImageDraw
files = sorted(Path("out").glob(sys.argv[2]))
cols = 4
w, h = 320, 240
sheet = Image.new("RGB", (cols * (w + 8), ((len(files) + cols - 1) // cols) * (h + 22)), "gray")
d = ImageDraw.Draw(sheet)
for i, f in enumerate(files):
    x, y = (i % cols) * (w + 8), (i // cols) * (h + 22)
    sheet.paste(Image.open(f), (x, y + 18))
    d.text((x + 2, y + 3), f.stem, fill="white")
sheet.save(sys.argv[1])
