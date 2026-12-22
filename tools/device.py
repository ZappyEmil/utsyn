"""Talk to a connected display over USB.

  python tools/device.py COM5 status
  python tools/device.py COM5 "demo 4" shot:aurora.png
  python tools/device.py /dev/ttyACM0 log:20

Each argument is a console command, or
  shot:FILE.png  save exactly what is on the panel
  log:SECONDS    print the log for a while
  wait:SECONDS   do nothing for a while
"""
import re
import sys
import time

import serial
from PIL import Image

W, H = 400, 300


class Device:
    def __init__(self, port):
        self.s = serial.Serial()
        self.s.port, self.s.baudrate, self.s.timeout = port, 115200, 0.05
        self.s.dtr = self.s.rts = False          # do not reset the board
        self.s.open()
        self.log = ""

    def read(self, seconds, until=None):
        got, end = "", time.time() + seconds
        while time.time() < end:
            got += self.s.read(65536).decode("utf-8", "replace")
            if until and re.search(until, got):
                break
        return got

    def ask(self, command, until=None, seconds=3):
        self.s.write((command + "\n").encode())
        return self.read(seconds, until)

    def shot(self, path=None):
        m = None
        for _ in range(3):
            m = re.search(r"SHOT ([0-9a-f]{%d}) END" % (W * H // 4), self.ask("shot", r" END\r?\n", 5))
            if m:
                break
        if not m:
            raise SystemExit("no screenshot came back")
        raw = bytes.fromhex(m[1])
        img = Image.frombytes("1", (W, H), bytes(b ^ 255 for b in raw))
        if path:
            img.save(path)
        return raw

    def status(self):
        m = re.search(r"STATUS (.*)", self.ask("status", r"STATUS .*\n"))
        return m[1].strip() if m else ""


if __name__ == "__main__":
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    d = Device(sys.argv[1])
    for a in sys.argv[2:]:
        if a.startswith("shot:"):
            d.shot(a[5:]); print("saved", a[5:])
        elif a.startswith("log:"):
            print(d.read(float(a[4:])))
        elif a.startswith("wait:"):
            time.sleep(float(a[5:]))
        elif a == "status":
            print(d.status())
        else:
            print(d.ask(a, seconds=0.6).strip())
