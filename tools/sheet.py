"""Contact sheet from PBM shots: sheet.py <dir> <out.png> [names...]"""
import sys
from pathlib import Path
from PIL import Image
d, out, names = Path(sys.argv[1]), sys.argv[2], sys.argv[3:]
files = [d / f"{n}.pbm" for n in names] if names else sorted(d.glob("*.pbm"))
cols = 2; rows = (len(files) + 1) // 2
sheet = Image.new("L", (cols * 816 + 16, rows * 616 + 16), 120)
for i, f in enumerate(files):
    im = Image.open(f).convert("L").resize((800, 600), Image.NEAREST)
    sheet.paste(im, (16 + i % cols * 816, 16 + i // cols * 616))
sheet.save(out)
