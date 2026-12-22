"""End-to-end test on a real board, over the USB cable. No Wi-Fi password needed.

  idf.py -B build-usbnet -DSDKCONFIG=build-usbnet/sdkconfig "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.usbnet" flash
  python tools/e2e.py COM5

Uses the real data services, so the PC must be online. The settings on the board are put back afterwards.
"""
import http.server
import json
import re
import sys
import threading
import time
import urllib.error
import urllib.request
from pathlib import Path

from usbnet import Net

ROOT = Path(__file__).resolve().parent.parent
BASE = "http://127.0.0.1:8377"
failed = []


def check(name, ok, note=""):
    print(f"{'ok  ' if ok else 'FAIL'} {name}{'  ' + str(note) if note != '' else ''}", flush=True)
    if not ok:
        failed.append(name)


def call(path, data=None, headers=None, timeout=20):
    if isinstance(data, (dict, list)):
        data = json.dumps(data).encode()
    r = urllib.request.Request(BASE + path, data=data, headers=headers or {})
    try:
        with urllib.request.urlopen(r, timeout=timeout) as f:
            return f.status, f.read()
    except urllib.error.HTTPError as e:
        return e.code, e.read()
    except OSError as e:
        return 0, repr(e).encode()


def pin_of(net):                                                # only test builds tell it over USB
    m = re.search(r"PIN (\d{6})", net.ask("pin", r"PIN \d+\r?\n"))
    return m[1] if m else None


class Home(http.server.BaseHTTPRequestHandler):                 # a home server that can be broken on purpose
    code = 200

    def do_GET(self):
        self.send_response(Home.code); self.end_headers()

    def log_message(self, *a):
        pass


def main(port):
    threading.Thread(target=http.server.HTTPServer(("127.0.0.1", 9477), Home).serve_forever, daemon=True).start()
    net = Net(port)
    net.ask("restart", seconds=0.5)
    check("the board comes online", bool(net.wait(r"online", 15)))
    check("the clock is set from the internet", bool(net.wait(r"time synchronised", 20)))

    code, page = call("/")
    check("the page is served", code == 200 and b"</html>" in page, f"{len(page)} bytes")
    code, st = call("/api/status")
    st = json.loads(st) if code == 200 else {}
    check("status", st.get("link") == "online" and st.get("ip") == "10.77.0.2", st)
    check("settings are closed by default", call("/api/config")[0] == 403)
    check("setup calls are closed once online", call("/api/scan")[0] == 403 and call("/api/wifi", {"ssid": "x"})[0] == 403)
    check("notes need the token", call("/api/note", {"text": "x"})[0] == 401)
    check("the screen is private", call("/api/screen.bmp")[0] == 403)

    net.ask("hold", seconds=1)
    pin = pin_of(net)
    key = {"X-Code": pin or ""}
    code, old = call("/api/config", headers=key)
    check("the code on the screen opens the settings", code == 200)
    old = json.loads(old)
    bearer = {"Authorization": "Bearer " + old.get("token", "")}
    check("a wrong code does not", call("/api/config", headers={"X-Code": "000000" if pin != "000000" else "111111"})[0] == 403)

    at = len(net.log)
    code, _ = call("/api/config", {"place": "Hamar", "lang": "nb", "priceArea": "NO1", "stopAName": "Hamar stasjon", "stopBName": "Oslo S",
                                   "watch": "Test = no\nHjemme | http://10.77.0.1:9477/", "motion": True}, key)
    check("settings are saved", code == 200)
    for job in ("places", "weather", "trips", "prices", "warnings", "aurora", "watch"):
        m = net.wait(rf"{job} (ok|failed) in (\d+) ms", 45, at)
        check(f"fetch {job}", bool(m) and m[1] == "ok", f"{m[2]} ms" if m else "never ran")
    code, cfg = call("/api/config", headers=key)
    cfg = json.loads(cfg)
    check("the place was found", cfg["placeName"] == "Hamar" and abs(cfg["lat"] - 60.79) < 0.1 and cfg["tz"].startswith("CET"), cfg["placeName"])
    check("the stops were found", cfg["stopA"].startswith("NSR:") and cfg["stopB"].startswith("NSR:"), f"{cfg['stopAName']} - {cfg['stopBName']}")

    Home.code = 503                                             # looked at further down
    broken = time.time()
    net.ask("boot", seconds=1.5)
    out = ROOT / "build/e2e"
    out.mkdir(parents=True, exist_ok=True)
    net.shot(out / "live.png")
    code, bmp = call("/api/screen.bmp", headers=bearer)
    check("the screen can be fetched with the token", code == 200 and bmp[:2] == b"BM", f"{len(bmp)} bytes")
    net.ask("key", seconds=1); net.shot(out / "live-numbers.png"); net.ask("boot", seconds=0.5)

    before = net.shot()
    code, _ = call("/api/note", {"id": "t", "text": "Vaskemaskinen er ferdig", "detail": "Kjelleren", "priority": 90, "minutes": 5}, bearer)
    time.sleep(1.2)
    check("a note is accepted and shown", code == 200 and net.shot(out / "note.png") != before)
    check("bad notes are refused", call("/api/note", b"not json", bearer)[0] == 400)
    check("oversized notes are refused", call("/api/note", {"text": "x" * 5000}, bearer)[0] == 400)
    code, _ = call("/api/note", {"id": "t", "text": ""}, bearer)
    check("a note can be withdrawn", code == 200)

    net.ask("hold", seconds=1)
    key = {"X-Code": pin_of(net) or ""}
    # Junk against the update: nothing may be written, and the board must keep running.
    check("an update without the code is refused", call("/api/update", b"\xe9" + b"\0" * 150000)[0] in (0, 403))
    check("a file that is not firmware is refused", call("/api/update", b"\0" * 150000, key)[0] in (0, 400))
    image = (ROOT / "firmware/build-usbnet/utsyn.bin").read_bytes()
    spoiled = image[:700000] + bytes(64) + image[700064:]
    check("a damaged firmware file is refused", call("/api/update", spoiled, key, 90)[0] == 400)
    check("still alive after junk", call("/api/status")[0] == 200)

    print("     waiting for the broken home server to be noticed ...", flush=True)
    end, down = broken + 150, False
    while time.time() < end and not down:
        time.sleep(5)
        down = "down=1" in net.status()
    check("a failing home server is noticed", down)
    net.ask("boot", seconds=0.5); net.shot(out / "down.png")
    Home.code = 200

    print("     cutting the network for a while ...", flush=True)
    s0, cut = net.status(), len(net.log)
    net.offline = True
    time.sleep(70)
    s1 = net.status()
    net.offline = False
    check("survives losing the network", "up=" in s1 and int(re.search(r"up=(\d+)", s1)[1]) > int(re.search(r"up=(\d+)", s0)[1]))
    at = len(net.log)
    check("recovers afterwards", bool(net.wait(r"watch ok", 100, at)))
    back = len(net.log)

    net.ask("hold", seconds=1)
    key = {"X-Code": pin_of(net) or ""}
    old.pop("token", None); old.pop("error", None)
    check("the old settings are put back", call("/api/config", old, key)[0] == 200)
    print("     " + net.status())

    slot = lambda: (re.search(r"slot=(\w+)", net.status()) or [0, "?"])[1]
    first = slot()
    net.ask("hold", seconds=1)
    at = len(net.log)
    t = time.time()
    code, _ = call("/api/update", image, {"X-Code": pin_of(net) or ""}, 90)
    check("an update is accepted", code == 200, f"{len(image) // 1024} kB in {time.time() - t:.0f} s")
    check("it restarts into the new version", bool(net.wait(r"version \d", 20, at)) and slot() != first, f"{first} -> {slot()}")
    at = len(net.log)
    net.ask("restart", seconds=1)                               # before it has proved itself: counts as a crash
    check("a version that fails early is rolled back", bool(net.wait(r"version \d", 20, at)) and slot() == first, slot())
    warn = re.findall(r"(?:Guru|assert|abort|panic|E \(\d+\)).*", net.log[:cut] + net.log[back:])   # failures during the cut are the point
    expected = ("esp_image", "esp_ota_ops")                    # the damaged file was meant to be noticed
    warn = [x for x in warn if not any(k in x for k in expected)]
    check("no errors in the log", not warn, warn[:5] or "")
    (out / "log.txt").write_text(net.log, encoding="utf-8")


main(sys.argv[1])
print(f"\n{len(failed)} failed" if failed else "\neverything passed")
sys.exit(bool(failed))
