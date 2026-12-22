"""Collect a finished firmware build in dist/ and in web/firmware/ for the installer.  python tools/release.py"""
import hashlib
import json
import re
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "firmware/build"
PARTS = {0x0: "bootloader/bootloader.bin", 0x8000: "partition_table/partition-table.bin", 0xF000: "ota_data_initial.bin", 0x20000: "utsyn.bin"}

version = re.search(r'PROJECT_VER "([^"]+)"', (ROOT / "firmware/CMakeLists.txt").read_text())[1]
if "CONFIG_UTSYN_USB_NET=y" in (ROOT / "firmware/sdkconfig").read_text():
    sys.exit("this is a test build")
# ESP-IDF keeps an old sdkconfig when the defaults change. A release must not.
config = set((ROOT / "firmware/sdkconfig").read_text().splitlines())
stale = [x for x in (ROOT / "firmware/sdkconfig.defaults").read_text().splitlines() if x and x[0] != "#" and x not in config]
if stale:
    sys.exit(f"firmware/sdkconfig does not follow the defaults, delete it and build again: {stale}")
app = (BUILD / "utsyn.bin").read_bytes()
if version.encode() not in app[:512]:
    sys.exit(f"the build is not version {version}, build again")
manifest = json.loads((ROOT / "web/manifest.json").read_text())
if manifest["version"] != version:
    sys.exit("web/manifest.json has another version")

dist, web = ROOT / "dist", ROOT / "web/firmware"
for d in (dist, web):
    d.mkdir(exist_ok=True)
full = bytearray()
for at, name in PARTS.items():
    b = (BUILD / name).read_bytes()
    full += b"\xff" * (at - len(full)) + b
    shutil.copy(BUILD / name, web / Path(name).name)
# The full image must not touch saved settings when somebody installs again, but a single file has to
# cover 0x9000-0xF000. It is left blank there, so "full" also means starting afresh.
(dist / f"utsyn-{version}-full.bin").write_bytes(full)
shutil.copy(BUILD / "utsyn.bin", dist / f"utsyn-{version}-update.bin")
files = sorted(dist.glob(f"utsyn-{version}-*.bin"))
(dist / "SHA256SUMS").write_text("".join(f"{hashlib.sha256(f.read_bytes()).hexdigest()}  {f.name}\n" for f in files), newline="\n")
print((dist / "SHA256SUMS").read_text(), end="")
