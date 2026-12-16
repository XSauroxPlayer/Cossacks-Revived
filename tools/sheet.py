"""Contact sheet of the test frames (<game>/shots/*.bmp) -> scratch/sheet.png.
Usage: python tools/sheet.py [cols] [width] [game folder, default game]"""
import sys
from pathlib import Path
from PIL import Image, ImageDraw
root = Path(__file__).resolve().parent.parent
files = sorted((root / (sys.argv[3] if len(sys.argv) > 3 else 'game') / 'shots').glob('*.bmp'))
cols = int(sys.argv[1]) if len(sys.argv) > 1 else 3
w = int(sys.argv[2]) if len(sys.argv) > 2 else 480
ims = []
for f in files:
    im = Image.open(f).convert('RGB')
    im = im.resize((w, im.height * w // im.width))
    ImageDraw.Draw(im).text((4, 4), f.stem, fill=(255, 255, 0))
    ims.append(im)
h = max(i.height for i in ims)
rows = (len(ims) + cols - 1) // cols
sheet = Image.new('RGB', (cols * w, rows * h))
for i, im in enumerate(ims):
    sheet.paste(im, (i % cols * w, i // cols * h))
sheet.save(root / 'scratch' / 'sheet.png')
print(len(ims), 'frames')
