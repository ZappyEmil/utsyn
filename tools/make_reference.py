"""Reference values for the tests, from zoneinfo and PyEphem.  uv run --with ephem --with tzdata python tools/make_reference.py"""
import math, random
from datetime import datetime, timezone
from pathlib import Path
from zoneinfo import ZoneInfo
import ephem
out = Path(__file__).resolve().parent.parent / "tests/data"
random.seed(7)
zones = ["Europe/Oslo", "Europe/London", "America/New_York", "America/St_Johns", "Australia/Sydney", "Asia/Kolkata", "America/Santiago", "Pacific/Auckland", "Asia/Tokyo", "Africa/Casablanca", "Europe/Dublin"]
rows = []
for z in zones:
    tz = ZoneInfo(z)
    ts = [random.randrange(1798761600, 1956528000) for _ in range(60)]   # 2027..2031
    # Both sides of every change in 2027.
    prev = None
    for t in range(1798761600, 1830297600, 1800):
        o = datetime.fromtimestamp(t, tz).utcoffset()
        if prev is not None and o != prev: ts += [t - 1, t]
        prev = o
    for t in ts:
        if z == "Africa/Casablanca": continue   # follows Ramadan; a POSIX rule cannot express it
        rows.append(f"{z} {t} {int(datetime.fromtimestamp(t, tz).utcoffset().total_seconds())}")
(out / "offsets.txt").write_text("\n".join(rows) + "\n", newline="\n")
rows = []
for lat, lon in [(60.8, 11.1), (69.65, 18.96), (51.5, -0.13), (-33.9, 151.2), (40.7, -74), (1.35, 103.8)]:
    for _ in range(40):
        t = random.randrange(1767225600, 1956528000)
        o = ephem.Observer(); o.lat, o.lon, o.pressure = str(lat), str(lon), 0
        o.date = datetime.fromtimestamp(t, timezone.utc).replace(tzinfo=None)
        s, m = ephem.Sun(o), ephem.Moon(o)
        el = (math.degrees(ephem.Ecliptic(m).lon) - math.degrees(ephem.Ecliptic(s).lon)) % 360 / 360
        rows.append(f"{lat} {lon} {t} {math.degrees(s.alt):.3f} {math.degrees(m.alt):.3f} {el:.4f}")
(out / "sky.txt").write_text("\n".join(rows) + "\n", newline="\n")
rows = []
for lat, lon in [(60.8, 11.1), (51.5, -0.13), (-33.9, 151.2)]:
    for d in range(0, 365, 23):
        t = 1798761600 + d * 86400
        o = ephem.Observer(); o.lat, o.lon, o.pressure, o.horizon = str(lat), str(lon), 0, "-0:34"   # refraction; PyEphem already uses the upper limb
        o.date = datetime.fromtimestamp(t, timezone.utc).replace(tzinfo=None)
        f = lambda e: int(e.datetime().replace(tzinfo=timezone.utc).timestamp())
        rows.append(f"{lat} {lon} {t} {f(o.next_rising(ephem.Sun()))} {f(o.next_setting(ephem.Sun()))}")
(out / "risings.txt").write_text("\n".join(rows) + "\n", newline="\n")
