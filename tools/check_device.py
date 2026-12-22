"""Compare what a connected display draws with the images the PC build draws.

  python tools/check_device.py COM5
"""
import sys
import time
from pathlib import Path

from device import Device

ROOT = Path(__file__).resolve().parent.parent
SCENES = ["winter-dusk", "morning-train", "midsummer", "autumn-rain", "aurora", "snow-night", "spring-quiet", "server-down", "grey-december"]

d = Device(sys.argv[1])
bad = 0
for i, name in enumerate(SCENES):
    d.ask(f"demo {i}", seconds=0.9)
    got = d.shot()
    want = (ROOT / "tests/golden" / f"{name}.pbm").read_bytes()[-15000:]
    diff = sum((a ^ b).bit_count() for a, b in zip(got, want))
    moving = name in ("autumn-rain", "snow-night")          # falling rain or snow is drawn on top
    ok = diff < (3000 if moving else 400)
    bad += not ok
    print(f"{'ok ' if ok else 'BAD'} {name:14} {diff:5} pixels differ{' (moving)' if moving else ''}")
d.ask("demo off")
sys.exit(bad > 0)
