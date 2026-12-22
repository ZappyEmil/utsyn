# Utsyn

**A window to the next 24 hours.** Open-source firmware for the [Waveshare ESP32-S3-RLCD-4.2](https://www.waveshare.com/wiki/ESP32-S3-RLCD-4.2), a paper-like reflective display.

![The display on a December afternoon: a woodcut landscape with snow ahead](docs/images/hero.png)

Most dashboards show you everything, all the time. Utsyn draws the coming day as a landscape you can read from across the room, and uses one line of text for the only thing worth knowing. When nothing is worth knowing, it tells you when the sun sets.

*Utsyn* is Norwegian for a view, an outlook. [Norsk innføring](README.nb.md).

![A winter day passing in the landscape](docs/images/day.gif)

## How to read it

Time runs from left to right. The cabin is now. The right edge is this time tomorrow.

| In the picture | Means |
| --- | --- |
| The ridge | Temperature. The warmest and coldest hours are marked like summits on a map |
| White slopes | It freezes at that hour |
| Night and day in the sky | Where the sun really sets and rises for your town |
| Sun and moon | Their highest point, with the true phase of the moon |
| Rain and snow | Falls at the hour it is due. It *moves* only while it is falling outside |
| Trees and smoke | Lean with the wind |
| Curtains of light | Northern lights, when the forecast is strong enough for your latitude and the sky is open |
| The train | Your next departure, rolling eight pixels a minute towards the cabin |
| The heavy part of the ruler | The four cheapest hours of electricity |

The bottom line is chosen by importance: severe weather, something at home that stopped answering, a train to catch, frost tonight, rain on the way, a note you sent it. Old data is never passed off as new. If a source goes quiet, its part of the picture disappears.

![Six scenes: frost, northern lights, midsummer, grey December, snow, a server down](docs/images/scenes.png)

## Buttons

| Button | Press | Hold |
| --- | --- | --- |
| **KEY** (middle) | The day in numbers, for a minute | 2 seconds: settings, with a QR code. 8 seconds: forget Wi-Fi and start setup again |
| **BOOT** | Dismiss the line, or go back | |

![The numbers page](docs/images/numbers.png)

## Install

You need the board and a USB-C data cable. **This replaces the firmware on the board, so [take a backup](docs/recovery.md) first if you want to go back.**

**From the browser.** Open [the project page](https://zappyemil.github.io/utsyn/) in Chrome or Edge, try the simulator, and press *Install over USB*.

**From the command line.** Download `utsyn-1.0.0-rc.1-full.bin` from [the releases](https://github.com/ZappyEmil/utsyn/releases):

```sh
pip install esptool
esptool --chip esp32s3 write-flash 0 utsyn-1.0.0-rc.1-full.bin
```

The display then shows a QR code. Scan it, choose your Wi-Fi, type the name of your town. That is all it needs. The other settings appear when you hold KEY for two seconds.

![The setup screen](docs/images/setup.png)

## What works where

| | |
| --- | --- |
| Landscape, weather, sun, moon, northern lights | Everywhere |
| Notes, watching things at home, room temperature | Everywhere |
| Severe weather warnings | Norway |
| Departures | Norway |
| Electricity prices | Norway, Sweden, Denmark |

The display speaks English and Norwegian. No account, no API key, and no server of ours: the board talks directly to the public sources.

## Send it a line

Anything on your network can put a note on the display.

```sh
curl -X POST http://DISPLAY/api/note -H "Authorization: Bearer TOKEN" \
  -d '{"id":"laundry","text":"The laundry is done","minutes":60}'
```

The settings page shows the address and token. See [the API](docs/api.md), with a recipe for Home Assistant.

## Know before you install

- This is a release candidate. It has been tested on one board. [What was tested, and what was not](docs/testing.md).
- The battery saver works by turning Wi-Fi off between updates. How long a charge lasts has not been measured.
- The room sensor sits next to warm parts and reads high, most of all on USB power. There is a correction in the settings.
- The panel has no backlight. It needs a lit room, like paper.
- Your Wi-Fi password is stored unencrypted on the board, as on most hobby devices. [Privacy and security](docs/privacy.md).

## Build it, change it

[Building and how it fits together](docs/building.md). The drawing code runs on a PC and in the browser as well as on the board, so you can work on the landscape without owning one.

## Thanks

- [weather_landscape](https://github.com/lds133/weather_landscape) by lds133, where a house in a landscape with the day ahead of it was already a weather forecast. Utsyn is written from scratch, but the idea comes from there.
- [Open-Meteo](https://open-meteo.com) (CC BY 4.0, free for non-commercial use), [MET Norway](https://api.met.no) (CC BY 4.0), [Entur](https://developer.entur.org) (NLOD), [NOAA SWPC](https://www.swpc.noaa.gov), [Hva koster strømmen](https://www.hvakosterstrommen.no), [Elpriset just nu](https://www.elprisetjustnu.se) and [Elprisen lige nu](https://www.elprisenligenu.dk).
- Gloock by Duong Tran and Fira Sans by Mozilla. [All licences](NOTICE).

Code under the [MIT licence](LICENSE).
