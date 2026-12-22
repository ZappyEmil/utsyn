// Made-up worlds for screenshots, tests and the browser simulator. Nothing here is real data.
#pragma once
#include <cmath>

#include "utsyn/clock.h"
#include "utsyn/scene.h"

namespace utsyn {

struct Scenario { const char* name; World w; Config cfg; int64_t now; };

struct Recipe {
  const char* name;
  double lat, lon;
  const char *tz, *place;
  int y, mo, d, h, mi;
  float mean, swing;             // temperature
  float cloud, wind;
  float wetFrom, wetTo, mm;      // hours from now
  float depth;
  int code;
  float kp;
  bool commute, power, watchDown;
};

inline Scenario cook(const Recipe& r, Lang lang) {
  Scenario s{r.name, {}, {}, 0};
  Config& c = s.cfg;
  c.lang = lang; c.lat = r.lat; c.lon = r.lon; c.located = true; c.placeName = r.place; c.tz = posixTz(r.tz);
  int64_t t = daysFromCivil(r.y, r.mo, r.d) * 86400 + r.h * 3600 + r.mi * 60;
  t -= offsetAt(c.tz, t);
  t -= 0;
  s.now = t;
  World& w = s.w;
  w.online = true;
  w.indoor = {true, 21.4f, 34};
  w.weather.fetched = t - 300; w.weather.code = r.code;
  const int64_t h0 = t - t % 3600 - 3 * 3600;
  for (int i = 0; i < 33; i++) {
    Hour h;
    h.t = h0 + i * 3600;
    const Civil l = local(c.tz, h.t);
    h.temp = r.mean + r.swing * cosf((l.hour - 15) / 24.0f * 6.2832f) + sinf(i * 1.7f) * 0.4f;
    const float dh = float(h.t - t) / 3600;
    const bool wet = dh >= r.wetFrom - 1 && dh < r.wetTo;
    h.cloud = std::fmax(0.f, std::fmin(100.f, wet ? 98 : r.cloud + 26 * sinf(i * 0.7f)));
    h.wind = std::fmax(0.f, r.wind * (1 + 0.35f * sinf(i * 0.45f)));
    if (wet) { h.rain = r.mm * (0.6f + 0.6f * fabsf(sinf(i * 1.1f))); if (h.temp < 1.2f) h.snow = h.rain * 0.9f; }
    h.depth = r.depth;
    w.weather.hours.push_back(h);
    if (h.t <= t) { w.weather.temp = h.temp; w.weather.wind = h.wind; }
  }
  if (r.kp > 0) { w.aurora.fetched = t; for (int i = -1; i < 9; i++) w.aurora.list.push_back({t - t % 10800 + i * 10800, r.kp - fabsf(i - 2.0f) * 0.25f}); }
  if (r.commute) {
    c.stopA = "NSR:StopPlace:1"; c.stopB = "NSR:StopPlace:2"; c.stopAName = "Hamar"; c.stopBName = "Oslo S";
    w.trips.fetched = t; w.trips.homeward = r.h > 12;
    for (int i = 0; i < 4; i++) w.trips.list.push_back({t + (17 + i * 30) * 60, t + (19 + i * 30) * 60, t + (65 + i * 30) * 60, "R22", "2", i == 2, false});
  }
  if (r.power) {
    c.priceArea = "NO1"; w.prices.minor = "\u00f8re"; w.prices.fetched = t;
    for (int i = 0; i < 30; i++) {
      const Civil l = local(c.tz, h0 + i * 3600);
      w.prices.hours.push_back({h0 + i * 3600, 1.05f + 0.55f * expf(-powf((l.hour - 8) / 2.4f, 2)) + 0.75f * expf(-powf((l.hour - 18) / 2.6f, 2)) - 0.42f * expf(-powf((l.hour - 3) / 3.0f, 2))});
    }
  }
  if (r.watchDown) { w.watches = {{"Jellyfin", true, t - 1500}, {"Home Assistant", false, 0}, {"NAS", false, 0}}; }
  return s;
}

inline const Recipe RECIPES[] = {
    //  name            lat    lon    tz                 place      y     m   d   h   mi  mean swing cloud wind wet........ mm   depth code kp  train power down
    {"winter-dusk", 60.79, 11.07, "Europe/Oslo", "Hamar", 2026, 12, 22, 14, 47, -3, 3.0f, 45, 3, 6, 14, 0.9f, 0.18f, 2, 0, false, true, false},
    {"morning-train", 60.79, 11.07, "Europe/Oslo", "Hamar", 2027, 2, 3, 7, 4, -4, 5.0f, 25, 2, 90, 91, 0, 0.25f, 1, 0, true, true, false},
    {"midsummer", 60.79, 11.07, "Europe/Oslo", "Hamar", 2027, 6, 21, 9, 30, 19, 6.0f, 22, 2, 90, 91, 0, 0, 1, 0, false, false, false},
    {"autumn-rain", 60.39, 5.32, "Europe/Oslo", "Bergen", 2026, 10, 14, 11, 12, 9, 2.2f, 90, 9, 0, 12, 2.4f, 0, 63, 0, false, false, false},
    {"aurora", 69.65, 18.96, "Europe/Oslo", "Troms\u00f8", 2027, 3, 2, 19, 26, -7, 3.0f, 8, 2, 90, 91, 0, 0.6f, 0, 6, false, false, false},
    {"snow-night", 60.79, 11.07, "Europe/Oslo", "Hamar", 2027, 1, 18, 21, 40, -2, 2.0f, 95, 4, -2, 9, 1.4f, 0.12f, 73, 0, false, true, false},
    {"spring-quiet", 60.79, 11.07, "Europe/Oslo", "Hamar", 2027, 4, 24, 6, 15, 8, 5.0f, 20, 2, 90, 91, 0, 0, 1, 0, false, false, false},
    {"server-down", 51.51, -0.13, "Europe/London", "London", 2027, 5, 11, 20, 5, 12, 4.0f, 50, 3, 90, 91, 0, 0, 2, 0, false, false, true},
    {"grey-december", 60.79, 11.07, "Europe/Oslo", "Hamar", 2026, 12, 22, 17, 9, 3, 0.6f, 100, 4, 2, 5, 0.3f, 0, 3, 0, true, true, false},
};
constexpr int RECIPE_COUNT = sizeof RECIPES / sizeof *RECIPES;

}  // namespace utsyn
