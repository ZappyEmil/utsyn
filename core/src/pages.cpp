// The page of numbers behind KEY, and the setup screens.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "../third_party/qrcodegen.h"
#include "utsyn/parse.h"
#include "utsyn/scene.h"

namespace utsyn {
namespace {

const char* pick(Lang l, const char* en, const char* nb) { return l == Lang::Nb ? nb : en; }
std::string num(const char* f, double v) { char b[32]; snprintf(b, sizeof b, f, v); return b; }

int qr(Canvas& c, int x, int y, int max, const std::string& s) {
  static uint8_t code[qrcodegen_BUFFER_LEN_FOR_VERSION(8)], tmp[qrcodegen_BUFFER_LEN_FOR_VERSION(8)];
  if (!qrcodegen_encodeText(s.c_str(), tmp, code, qrcodegen_Ecc_MEDIUM, 1, 8, qrcodegen_Mask_AUTO, true)) return 0;
  const int n = qrcodegen_getSize(code), k = max / n;
  for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) if (qrcodegen_getModule(code, i, j)) c.fill(x + i * k, y + j * k, k, k, true);
  return n * k;
}
std::string wifiEscape(const std::string& s) {
  std::string o;
  for (char ch : s) { if (std::string("\\;,:\"").find(ch) != std::string::npos) o += '\\'; o += ch; }
  return o;
}

}  // namespace

void drawNumbers(Canvas& c, const World& w, const Config& cfg, int64_t now) {
  const Lang l = cfg.lang;
  c.clear();
  c.text(font_title, 10, 24, dateText(cfg, now));
  c.text(font_title, W - 10, 24, clockText(cfg, now), true, Align::Right);
  c.fill(10, 32, W - 20, 2, true);

  // Weather, every third hour.
  int y = 50;
  std::vector<const Hour*> hs;
  for (const Hour& h : w.weather.hours)
    if (h.t + 3600 > now && (hs.empty() || h.t >= hs.back()->t + 10800) && hs.size() < 8) hs.push_back(&h);
  if (hs.empty()) c.text(font_text, 10, 70, pick(l, "No forecast yet", "Ingen v\u00e6rmelding enn\u00e5"));
  for (size_t i = 0; i < hs.size(); i++) {
    const int x = 54 + int(i) * 45;
    const Hour& h = *hs[i];
    // Sum the rain over the three hours the column stands for; wind is the strongest of them.
    float mm = 0, ms = 0;
    for (const Hour& q : w.weather.hours) if (q.t >= h.t && q.t < h.t + 10800) { mm += q.rain; ms = std::max(ms, q.wind); }
    const Civil t = local(cfg.tz, h.t);
    c.text(font_small, x, y, i ? num("%02.0f", cfg.clock12 ? (t.hour % 12 ? t.hour % 12 : 12) : t.hour) : pick(l, "now", "n\u00e5"), true, Align::Center);
    c.text(font_title, x + 3, y + 25, tempText(cfg, h.temp), true, Align::Center);
    c.text(font_small, x, y + 43, mm >= 0.05f ? num("%.1f", mm) : "\u2013", true, Align::Center);
    c.text(font_small, x, y + 60, num("%.0f", ms), true, Align::Center);
  }
  if (!hs.empty()) { c.text(font_small, 10, y + 43, "mm"); c.text(font_small, 10, y + 60, "m/s"); }

  // Power prices as bars; the hour we are in is solid.
  y = 122;
  std::vector<Price> ps;
  for (const Price& p : w.prices.hours) if (p.t + 3600 > now && ps.size() < 24) ps.push_back(p);
  const bool power = ps.size() >= 4;
  if (power) {
    c.fill(10, y, W - 20, 1, true);
    float hi = 0.01f, lo = 0;
    for (const Price& p : ps) { hi = std::max(hi, p.v); lo = std::min(lo, p.v); }
    c.text(font_large, 10, y + 47, num("%.0f", ps[0].v * 100));
    c.text(font_small, 10, y + 65, w.prices.minor + pick(l, " per kWh now", " per kWh n\u00e5"));
    const int bx = 124, bw = (W - 10 - bx) / 24, top = y + 10, base = y + 62;
    for (size_t i = 0; i < ps.size(); i++) {
      const int h = std::max(2, int((ps[i].v - lo) / (hi - lo) * (base - top)));
      const int x = bx + int(i) * bw;
      c.fill(x, base - h, bw - 2, h, true);
      if (i) c.fill(x + 1, base - h + 1, bw - 4, h - 2, false);
      const int hr = local(cfg.tz, ps[i].t).hour;
      if (hr % 6 == 0) c.text(font_small, x + bw / 2 - 1, base + 14, num("%02.0f", hr), true, Align::Center);
    }
    c.fill(bx, base, bw * int(ps.size()) - 2, 1, true);
    y = 206;
  }

  // Departures, or the state of the house when there are none to show.
  c.fill(10, y, W - 20, 1, true);
  y += 22;
  int rows = 0;
  const int maxRows = power ? 3 : 6;
  if (!cfg.stopA.empty()) {
    const std::string to = w.trips.homeward ? cfg.stopAName : cfg.stopBName;
    for (const Trip& t : w.trips.list) {
      if (rows >= maxRows || t.expected < now - 30 || now - w.trips.fetched > 3600) continue;
      const int m = int(t.expected / 60 - now / 60), late = int((t.expected - t.aimed + 30) / 60);
      c.text(font_text, 10, y, clockText(cfg, t.cancelled ? t.aimed : t.expected));
      std::string mid = to;
      if (t.cancelled) mid += pick(l, ", cancelled", ", innstilt");
      else if (t.bus) mid += pick(l, ", bus", ", buss");
      else if (!t.track.empty()) mid += pick(l, ", track ", ", spor ") + t.track;
      if (!t.cancelled && late >= 2) mid += num(pick(l, ", %.0f min late", ", %.0f min sen"), late);
      c.text(font_text, 74, y, Canvas::fit(font_text, mid, 236));
      if (t.cancelled) c.fill(10, y - 6, Canvas::width(font_text, clockText(cfg, t.aimed)), 2, true);
      else c.text(font_text, W - 10, y, m < 100 ? num("%.0f min", std::max(0, m)) : clockText(cfg, t.arrive), true, Align::Right);
      y += 21; rows++;
    }
  }
  if (rows < maxRows && w.indoor.ok) {
    c.text(font_text, 10, y, pick(l, "Inside", "Inne"));
    c.text(font_text, 74, y, tempText(cfg, w.indoor.temp) + num(pick(l, ", %.0f %% humidity", ", %.0f %% luftfuktighet"), w.indoor.humidity));
    y += 21; rows++;
  }
  if (rows < maxRows && !w.watches.empty()) {
    int up = 0;
    for (const Watch& q : w.watches) up += !q.down;
    c.text(font_text, 10, y, pick(l, "Watch", "Vakt"));
    char b[60];
    snprintf(b, sizeof b, pick(l, "%d of %d answering", "%d av %d svarer"), up, int(w.watches.size()));
    c.text(font_text, 74, y, b);
    y += 21; rows++;
  }
  if (rows < maxRows && w.battery >= 0) {
    c.text(font_text, 10, y, pick(l, "Battery", "Batteri"));
    c.text(font_text, 74, y, num("%.0f %%", w.battery));
    y += 21; rows++;
  }
  if (rows < maxRows && cfg.located) c.text(font_text, 10, y + (rows > 3 ? 0 : 6), almanac(cfg, now));
}

void drawSetup(Canvas& c, Lang l, const std::string& ssid, const std::string& pass, const std::string& url) {
  c.clear();
  c.text(font_title, 16, 36, "Utsyn");
  c.text(font_text, 16, 58, pick(l, "A window to the next 24 hours", "Et vindu mot det neste d\u00f8gnet"));
  c.fill(16, 72, W - 32, 2, true);
  qr(c, 16, 92, 176, "WIFI:T:WPA;S:" + wifiEscape(ssid) + ";P:" + wifiEscape(pass) + ";;");
  const int x = 212;
  c.text(font_text, x, 106, pick(l, "1. Scan to join", "1. Skann og koble til"));
  c.text(font_small, x, 126, ssid);
  c.text(font_small, x, 143, pick(l, "Password ", "Passord ") + pass);
  c.text(font_text, x, 184, pick(l, "2. Fill in the page", "2. Fyll ut siden"));
  c.text(font_small, x, 204, pick(l, "It opens by itself, or", "Den \u00e5pner seg selv, eller"));
  c.text(font_small, x, 221, pick(l, "go to ", "g\u00e5 til ") + url);
}

void drawSettings(Canvas& c, Lang l, const std::string& url, const std::string& pin) {
  c.clear();
  c.text(font_title, 16, 36, pick(l, "Settings", "Innstillinger"));
  c.text(font_text, 16, 58, pick(l, "Open on a phone or computer on the same Wi-Fi", "\u00c5pne p\u00e5 mobil eller PC p\u00e5 samme Wi-Fi"));
  c.fill(16, 72, W - 32, 2, true);
  qr(c, 16, 92, 176, url + "/?code=" + pin);
  c.text(font_text, 212, 106, pick(l, "Scan, or go to", "Skann, eller g\u00e5 til"));
  c.text(font_small, 212, 126, Canvas::fit(font_small, url, 180));
  c.text(font_text, 212, 166, pick(l, "Code", "Kode"));
  c.text(font_large, 210, 210, pin.substr(0, 3) + pin.substr(3));
  c.text(font_small, 212, 244, pick(l, "Closes after 10 minutes.", "Lukkes etter 10 minutter."));
  c.text(font_small, 212, 261, pick(l, "KEY closes it now.", "KEY lukker n\u00e5."));
}

void drawMessage(Canvas& c, const std::string& title, const std::string& line) {
  c.clear();
  std::string a, b;
  Canvas::wrap2(font_text, line, W - 60, a, b);
  c.text(font_title, W / 2, 144, Canvas::fit(font_title, title, W - 20), true, Align::Center);
  c.text(font_text, W / 2, 172, a, true, Align::Center);
  c.text(font_text, W / 2, 192, b, true, Align::Center);
}

}  // namespace utsyn
