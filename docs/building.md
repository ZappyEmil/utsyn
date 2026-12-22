# Building, and how it fits together

```
core/       The landscape, the choice of the line, and reading the data. C++17, no ESP-IDF
firmware/   What needs the board: panel, buttons, sensors, Wi-Fi, web page, updates
sim/        Invented days, used by the tests, the simulator and the demo mode
web/        The project page. The simulator is core/ compiled to WebAssembly
tests/      Unit tests, recorded answers from the services, and golden images
tools/      Everything that is run by hand
```

`core/` is a function from *what is known* and *what time it is* to 15 000 bytes of pixels. It does not know what a display is. That is why the same picture comes out on a PC, in a browser and on the panel, to the pixel, and why you can work on it without a board.

## On a PC

Python 3.10 or newer. The C++ compiler comes along as a Python package.

```sh
pip install -r tools/requirements.txt
python tools/host.py test         # unit tests and golden images
python tools/host.py shots en     # draws every scene to build/shots/
python tools/host.py golden       # accept the new images, after looking at them
python tools/host.py wasm         # rebuilds web/utsyn.wasm
python -m http.server -d web      # the simulator, at http://localhost:8000
```

## The firmware

[ESP-IDF 5.5](https://docs.espressif.com/projects/esp-idf/en/v5.5.7/esp32s3/get-started/). Built and tested with 5.5.7.

```sh
cd firmware
idf.py build
idf.py -p PORT flash
```

On Windows, `tools\idf.ps1 build` does the same without an activated terminal. Set `IDF_PATH` if ESP-IDF is not in `E:\esp\idf`.

If you hand out your own build, set *Contact shown to the public data services* in `idf.py menuconfig`. MET Norway asks clients to say who runs them.

`python tools/release.py` gathers a finished build in `dist/`, with checksums, and gives the project page the files its installer needs.

## On a real board

```sh
python tools/check_device.py PORT     # does the panel show what the PC draws?
python tools/device.py PORT status "demo 4" shot:aurora.png
```

The end-to-end test needs no Wi-Fi password. A test build gets its network through the USB cable, and the PC plays router:

```sh
cd firmware
idf.py -B build-usbnet -DSDKCONFIG=build-usbnet/sdkconfig "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.usbnet" build flash
cd ..
python tools/e2e.py PORT
```

It takes about four minutes and uses the real services.

## Adding something

- **A new thing for the line**: add a signal in `core/src/signals.cpp` with an honest priority, and a test. The scale is in [the API notes](api.md).
- **A new source**: a parser in `core/src/parse.cpp` with a recorded answer in `tests/data/`, and a job in `firmware/main/net.cpp`. No keys, and stale data must disappear by itself.
- **A language**: the texts are in pairs, `pick(lang, "English", "Norsk")`. A third needs that to grow. An issue first, please.
- **Another board**: `panel.cpp` and `board.cpp`. The picture is drawn for 400 × 300 in one bit.
