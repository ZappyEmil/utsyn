"""Images for the documentation, drawn by the real code. Needs node and web/utsyn.wasm.  python tools/make_media.py"""
import subprocess
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "docs/images"
INK, PANEL = (22, 26, 24), (213, 218, 212)


def frames(scene, minutes, lang=0, page=0):
    raw = subprocess.run(["node", str(ROOT / "tools/film.mjs"), str(scene), ",".join(map(str, minutes)), str(lang), str(page)], check=True, capture_output=True).stdout
    for i in range(0, len(raw), 15000):
        im = Image.frombytes("1", (400, 300), raw[i:i + 15000]).convert("P")
        im.putpalette([*PANEL, *INK] if im.getextrema()[1] == 1 else [*PANEL] * 255 + [*INK])
        yield im.convert("RGB")


def big(im, k=2):
    return im.resize((im.width * k, im.height * k), Image.NEAREST)


def framed(im, b=28):
    o = Image.new("RGB", (im.width + 2 * b, im.height + 2 * b), INK)
    o.paste(im, (b, b))
    return o


def pbm(name):
    im = Image.open(ROOT / "tests/golden" / f"{name}.pbm").convert("L")
    o = Image.new("RGB", im.size, PANEL)
    o.paste(INK, mask=im.point(lambda v: 255 - v))
    return o


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    framed(big(pbm("winter-dusk"))).save(OUT / "hero.png", optimize=True)
    names = ["morning-train", "aurora", "midsummer", "grey-december", "snow-night", "server-down"]
    sheet = Image.new("RGB", (2 * 800 + 3 * 28, 3 * 600 + 4 * 28), INK)
    for i, n in enumerate(names):
        sheet.paste(big(pbm(n)), (28 + i % 2 * 828, 28 + i // 2 * 628))
    sheet.save(OUT / "scenes.png", optimize=True)
    for n in ("numbers", "setup"):
        framed(big(pbm(n))).save(OUT / f"{n}.png", optimize=True)
    # A winter day from dusk to dusk, ten minutes at a time.
    day = [framed(f, 14).quantize(2, dither=Image.Dither.NONE) for f in frames(0, range(0, 1081, 10))]
    day[0].save(OUT / "day.gif", save_all=True, append_images=day[1:], duration=[1500] + [110] * (len(day) - 2) + [1500], loop=0, optimize=False)
    for f in sorted(OUT.iterdir()):
        print(f.name, f.stat().st_size // 1024, "kB")
