"""Compare what a connected display draws with the images the PC build draws.

  python tools/check_device.py COM5
"""
import sys
import time

from device import Device
from host import BUILD, shots

SCENES = ["winter-dusk", "morning-train", "midsummer", "autumn-rain", "aurora", "snow-night", "spring-quiet", "server-down", "grey-december"]

for lang in ("en", "nb"):                                    # the display draws in the language it is set to
    shots(lang, BUILD / f"shots-{lang}")
d = Device(sys.argv[1])
bad = 0
for i, name in enumerate(SCENES):
    d.ask(f"demo {i}", seconds=0.9)
    got = d.shot()
    diff = min(sum((a ^ b).bit_count() for a, b in zip(got, (BUILD / f"shots-{lang}" / f"{name}.pbm").read_bytes()[-15000:])) for lang in ("en", "nb"))
    moving = name in ("autumn-rain", "snow-night")          # falling rain or snow is drawn on top
    ok = diff < (3000 if moving else 400)
    bad += not ok
    print(f"{'ok ' if ok else 'BAD'} {name:14} {diff:5} pixels differ{' (moving)' if moving else ''}")
d.ask("demo off")
sys.exit(bad > 0)
