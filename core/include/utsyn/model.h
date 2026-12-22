// Everything the display knows about the world, and everything the user can set.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace utsyn {

struct Hour {
  int64_t t = 0;        // start of the hour, unix seconds
  float temp = 0;       // C
  float rain = 0;       // mm of water that hour, snow included
  float snow = 0;       // cm of fresh snow that hour
  float wind = 0;       // m/s
  float cloud = 0;      // 0..100 %
  float depth = 0;      // m of snow on the ground
};
struct Weather {
  int64_t fetched = 0;
  float temp = 0, wind = 0;
  int code = 0;         // WMO weather code
  std::vector<Hour> hours;
};
struct Price { int64_t t; float v; };      // per kWh in the major currency unit
struct Prices {
  int64_t fetched = 0;
  std::string minor;                       // "\u00f8re"
  std::vector<Price> hours;
};
struct Trip {
  int64_t aimed = 0, expected = 0, arrive = 0;
  std::string line, track;
  bool cancelled = false, bus = false;
};
struct Trips { int64_t fetched = 0; bool homeward = false; std::vector<Trip> list; };
struct Kp { int64_t t; float kp; };
struct Aurora { int64_t fetched = 0; std::vector<Kp> list; };
struct Warning { std::string text; int level = 1; int64_t from = 0, until = 0; };   // 1 yellow, 2 orange, 3 red
struct Warnings { int64_t fetched = 0; std::vector<Warning> list; };
struct Watch { std::string name; bool down = false; int64_t since = 0; };
struct Note { std::string id, text, detail; int priority = 50; int64_t until = 0; };
struct Indoor { bool ok = false; float temp = 0, humidity = 0; };

struct World {
  Weather weather;
  Prices prices;
  Trips trips;
  Aurora aurora;
  Warnings warnings;
  std::vector<Watch> watches;
  std::vector<Note> notes;
  Indoor indoor;
  int battery = -1;       // percent, -1 = no battery
  bool online = false;
};

enum class Lang { En, Nb };

struct Config {
  std::string place;                 // as typed; resolved to the fields below
  std::string placeName, country, tz = "UTC0";
  double lat = 0, lon = 0;
  bool located = false;
  Lang lang = Lang::En;
  bool fahrenheit = false, clock12 = false;
  bool motion = true;                // falling snow and rain while it is happening
  bool saver = false;                // battery: Wi-Fi off between fetches
  std::string priceArea;             // NO1..NO5, SE1..SE4, DK1, DK2, or empty
  std::string stopA, stopB;          // Entur stop place ids: home, away
  std::string stopAName, stopBName;
  int outFrom = 6, outTo = 9, backFrom = 14, backTo = 18;   // local hours
  int walk = 10;                     // minutes from the door to the platform
  std::string watch;                 // "Name | http://host/path" per line
  float tempOffset = 0;              // calibration of the indoor sensor
};

}  // namespace utsyn
