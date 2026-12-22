"""Build and run the core on a PC, without ESP-IDF. Needs: pip install -r tools/requirements.txt

    python tools/host.py shots [en|nb]    render every scene to build/shots/
    python tools/host.py test             run the unit tests and compare golden images
    python tools/host.py golden           accept the current images as golden
    python tools/host.py wasm             build web/utsyn.wasm for the browser simulator
"""
import subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
CC = [sys.executable, "-m", "ziglang"]
CORE = [*(ROOT / "core/src").glob("*.cpp"), ROOT / "core/third_party/cJSON.c", ROOT / "core/third_party/qrcodegen.c"]
HEADERS = [*(ROOT / "core").rglob("*.h"), *(ROOT / "sim").glob("*.h"), *(ROOT / "tests").glob("*.h")]


def build(name, sources, flags=(), link=(), suffix=".exe" if sys.platform == "win32" else ""):
    obj = BUILD / f"obj-{name if flags else 'host'}"
    obj.mkdir(parents=True, exist_ok=True)
    newest = max(h.stat().st_mtime for h in HEADERS)

    def one(src):
        out = obj / (src.name + ".o")
        if out.exists() and out.stat().st_mtime > max(src.stat().st_mtime, newest):
            return out
        lang = ["cc", "-std=c11"] if src.suffix == ".c" else ["c++", "-std=c++17", "-Wall", "-Wextra"]
        subprocess.run([*CC, *lang, "-O2", *flags, f"-I{ROOT/'core/include'}", f"-I{ROOT/'sim'}", "-c", str(src), "-o", str(out)], check=True)
        return out

    with ThreadPoolExecutor(6) as pool:
        objects = list(pool.map(one, [*CORE, *sources]))
    exe = BUILD / "bin" / (name + suffix)                       # not next to the folders with the same names
    exe.parent.mkdir(exist_ok=True)
    subprocess.run([*CC, "c++", *flags, *link, *map(str, objects), "-o", str(exe)], check=True)
    return exe


def shots(lang, out):
    out.mkdir(parents=True, exist_ok=True)
    subprocess.run([str(build("shots", [ROOT / "sim/shots.cpp"])), str(out), lang], check=True)


if __name__ == "__main__":
    what = sys.argv[1] if len(sys.argv) > 1 else "test"
    if what == "shots":
        shots(sys.argv[2] if len(sys.argv) > 2 else "en", BUILD / "shots")
    elif what == "golden":
        shots("en", ROOT / "tests/golden")
    elif what == "test":
        ok = subprocess.run([str(build("tests", [ROOT / "tests/tests.cpp"])), str(ROOT / "tests/data")]).returncode == 0
        shots("en", BUILD / "shots")
        for g in sorted((ROOT / "tests/golden").glob("*.pbm")):
            a, b = g.read_bytes(), (BUILD / "shots" / g.name).read_bytes()
            diff = sum((x ^ y).bit_count() for x, y in zip(a, b))
            if diff > 400:   # tolerate rounding differences between compilers
                ok = False
                print(f"GOLDEN {g.name}: {diff} pixels differ")
        print("OK" if ok else "FAILED")
        sys.exit(not ok)
    elif what == "wasm":
        exports = ["utsyn_render", "utsyn_buffer", "utsyn_count", "utsyn_name", "utsyn_signal"]
        exe = build("wasm", [ROOT / "web/sim.cpp"], ["-target", "wasm32-wasi", "-fno-exceptions"],
                    ["-mexec-model=reactor", "-s", *[f"-Wl,--export={e}" for e in exports]], ".wasm")
        (ROOT / "web/utsyn.wasm").write_bytes(exe.read_bytes())
        print("web/utsyn.wasm", exe.stat().st_size, "bytes")
    else:
        sys.exit(__doc__)
