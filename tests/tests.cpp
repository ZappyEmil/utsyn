// Unit tests for the core. Reference data comes from zoneinfo and PyEphem (tools/make_reference.py)
// and from recorded responses of the real services.
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "scenarios.h"
#include "utsyn/parse.h"
using namespace utsyn;

static int failed = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static std::string dir;
static std::string slurp(const char* n) {
  std::ifstream f(dir + "/" + n, std::ios::binary);
  std::stringstream s; s << f.rdbuf();
  if (s.str().empty()) { printf("missing %s\n", n); exit(2); }
  return s.str();
}

static void timeZones() {
  std::ifstream f(dir + "/offsets.txt");
  std::string z; long long t; int off, bad = 0, n = 0;
  while (f >> z >> t >> off) { n++; const char* tz = posixTz(z); if (!tz || offsetAt(tz, t) != off) { if (!bad++) printf("  %s %lld want %d\n", z.c_str(), t, off); } }
  CHECK(n > 500); CHECK(bad == 0);
  CHECK(posixTz("Mars/Olympus") == nullptr);
  const std::string oslo = posixTz("Europe/Oslo");
  // 25 October 2026 has 25 hours, 28 March 2027 has 23.
  const int64_t a = localMidnight(oslo, 1792922400 + 3600 * 5), b = localMidnight(oslo, a + 26 * 3600);
  CHECK(b - a == 25 * 3600);
  const Civil c = local(oslo, 1797947400);
  CHECK(c.year == 2026 && c.month == 12 && c.day == 22 && c.weekday == 2);
}

static void sky() {
  std::ifstream f(dir + "/sky.txt");
  double lat, lon, sa, ma, ph, es = 0, em = 0, ep = 0; long long t; int n = 0;
  while (f >> lat >> lon >> t >> sa >> ma >> ph) {
    n++;
    es = std::max(es, fabs(sun(t, lat, lon).alt - sa));
    em = std::max(em, fabs(moon(t, lat, lon).alt - ma));
    double d = fabs(moonPhase(t) - ph); if (d > 0.5) d = 1 - d;
    ep = std::max(ep, d);
  }
  printf("  sun within %.3f deg, moon within %.2f deg, phase within %.4f\n", es, em, ep);
  CHECK(n > 200); CHECK(es < 0.05); CHECK(em < 0.6); CHECK(ep < 0.003);
  std::ifstream g(dir + "/risings.txt");
  long long up, down; int worst = 0; n = 0;
  while (g >> lat >> lon >> t >> up >> down) {
    n++;
    worst = std::max(worst, std::max(abs(int(nextSun(t, lat, lon, true) - up)), abs(int(nextSun(t, lat, lon, false) - down))));
  }
  printf("  sunrise and sunset within %d s\n", worst);
  CHECK(n > 40); CHECK(worst < 60);
  CHECK(dayLength(1797980400, 69.65, 18.96) == 0);          // Tromso in December
  CHECK(dayLength(1813615200, 69.65, 18.96) >= 86390);      // and in June
}

static void parsing() {
  Config c;
  CHECK(parsePlace(slurp("place.json"), c));
  CHECK(c.placeName == "Hamar" && c.country == "NO" && c.located && fabs(c.lat - 60.79) < 0.05 && c.tz == posixTz("Europe/Oslo"));
  CHECK(!parsePlace("{\"generationtime_ms\":0.1}", c));     // no hits
  Weather w;
  CHECK(parseWeather(slurp("weather.json"), 1000, w));
  CHECK(w.hours.size() == 33 && w.hours[1].t - w.hours[0].t == 3600 && w.fetched == 1000);
  Weather keep = w;
  CHECK(!parseWeather("<html>502</html>", 2000, w) && w.fetched == keep.fetched);
  Prices p;
  CHECK(parsePrices(slurp("prices-NO1.json"), "NO1", p, false));
  CHECK(p.hours.size() == 24 && fabsf(p.hours[0].v - 1.59526f * 1.25f) < 0.001f);
  CHECK(parsePrices(slurp("prices-NO1.json"), "NO1", p, true) && p.hours.size() == 24);   // same day twice adds nothing
  CHECK(parsePrices(slurp("prices-SE3.json"), "SE3", p, false));
  CHECK(p.hours.size() == 24 && fabsf(p.hours[0].v - (1.37873f + 1.36421f + 1.34599f + 1.26419f) / 4 * 1.25f) < 0.001f);
  Trips t;
  CHECK(parseTrips(slurp("trips.json"), 5, true, t));
  CHECK(t.homeward && t.list.size() >= 3 && !t.list[0].bus && !t.list[0].track.empty() && t.list[0].arrive > t.list[0].expected);
  CHECK(!parseTrips("{\"errors\":[]}", 5, true, t));
  std::string id, name;
  CHECK(parseStop(slurp("stop.json"), id, name) && id == "NSR:StopPlace:60045" && name == "Hamar");
  Aurora a;
  CHECK(parseAurora(slurp("aurora.json"), 1797947400, a) && a.list.size() >= 8);
  Warnings x;
  CHECK(parseWarnings(slurp("warnings.json"), 1797947400, x));
  CHECK(x.list.size() == 2 && !x.list[0].text.empty() && x.list[0].until > x.list[0].from);
  CHECK(isoTime("2026-12-22T15:10:00+01:00") == 1797948600 && isoTime("2026-12-22T14:10:00Z") == 1797948600 && !isoTime("soon") && !isoTime(nullptr));
  Note n;
  CHECK(parseNote("{\"text\":\"Laundry is done\",\"minutes\":30}", 100, n) && n.until == 1900 && n.priority == 60 && n.id == "note");
  CHECK(parseNote("{\"id\":\"a\",\"text\":\"\"}", 100, n) && n.until == 0);
  CHECK(!parseNote("[]", 100, n) && !parseNote("nope", 100, n));
  CHECK(watchList("NAS | http://10.0.0.2/\nbad line\n X|ftp://no\n | http://x\nHA|https://ha.local/").size() == 2);
  CHECK(urlEncode("Å s") == "%C3%85%20s");
}

static void settings() {
  Config a, b;
  a.place = "Bod\u00f8 \"nord\""; a.lang = Lang::Nb; a.lat = 67.28; a.stopA = "NSR:StopPlace:60045"; a.walk = 7; a.tempOffset = -1.5f; a.watch = "A | http://a\nB | http://b";
  CHECK(loadConfig(saveConfig(a), b));
  CHECK(b.place == a.place && b.lang == a.lang && b.lat == a.lat && b.stopA == a.stopA && b.walk == 7 && b.tempOffset == -1.5f && b.watch == a.watch);
  CHECK(loadConfig("{\"walk\":9999,\"stopA\":\"x\\\"}){evil}\"}", b) && b.walk == 90 && b.stopA.empty());
  CHECK(b.place == a.place);                                 // absent fields stay
  CHECK(!loadConfig("garbage", b));
}

static const Signal* find(const std::vector<Signal>& s, const std::string& id) {
  for (auto& x : s) if (!x.id.compare(0, id.size(), id)) return &x;
  return nullptr;
}

static void attention() {
  auto run = [](int i) { const Scenario s = cook(RECIPES[i], Lang::En); return findSignals(s.w, s.cfg, s.now); };
  auto dusk = run(0);
  CHECK(!dusk.empty() && dusk[0].text.find("Snow from 20:00") == 0);
  auto train = run(1);
  CHECK(train[0].id.find("trip-") == 0 && train[0].detail.find("Leave in 9 min") != std::string::npos);
  CHECK(find(train, "cancel-") && find(train, "cancel-")->priority < 50);     // not the one you would take
  CHECK(run(2).empty() || run(2)[0].priority < QUIET_BELOW);                    // a fine summer day is quiet
  CHECK(run(3)[0].text == "Rain until around midnight");
  CHECK(run(4)[0].id.find("aurora-") == 0);
  CHECK(run(7)[0].text == "Jellyfin is down");

  Scenario s = cook(RECIPES[1], Lang::En);
  s.w.trips.list[0].cancelled = true;                                           // the next one is cancelled
  auto c = findSignals(s.w, s.cfg, s.now);
  CHECK(c[0].id.find("cancel-") == 0 && c[0].priority == 88);
  s.w.trips.fetched -= 3600;                                                    // old times are not shown as current
  CHECK(!find(findSignals(s.w, s.cfg, s.now), "trip-"));
  s = cook(RECIPES[1], Lang::En);
  CHECK(!find(findSignals(s.w, s.cfg, s.now + 3 * 86400), "trip-"));            // Saturday
  s = cook(RECIPES[0], Lang::En);
  s.w.weather.fetched -= 7 * 3600;
  auto old = findSignals(s.w, s.cfg, s.now);
  CHECK(find(old, "stale") && !find(old, "wet-"));                              // a stale forecast is never presented as news
  s.w.notes.push_back({"x", "Door open", "", 99, s.now + 60});
  CHECK(findSignals(s.w, s.cfg, s.now)[0].text == "Door open");
  CHECK(!find(findSignals(s.w, s.cfg, s.now + 61), "note-"));
  // The identity of a signal is stable through the minutes, so dismissing it sticks.
  s = cook(RECIPES[0], Lang::En);
  CHECK(findSignals(s.w, s.cfg, s.now)[0].id == findSignals(s.w, s.cfg, s.now + 1800)[0].id);
  CHECK(tempText(s.cfg, -0.4f) == "0\u00b0" && tempText(s.cfg, -3.6f) == "\u22124\u00b0");
  s.cfg.fahrenheit = true; s.cfg.clock12 = true;
  CHECK(tempText(s.cfg, -40) == "\u221240\u00b0" && clockText(s.cfg, s.now) == "2:47");
}

static void drawing() {
  static Canvas a, b;
  for (const Recipe& r : RECIPES) {
    const Scenario s = cook(r, Lang::Nb);
    const auto sig = findSignals(s.w, s.cfg, s.now);
    drawScene(a, s.w, s.cfg, s.now, sig); drawScene(b, s.w, s.cfg, s.now, sig);
    CHECK(!memcmp(a.buf, b.buf, sizeof a.buf));                                  // deterministic
  }
  // Nothing known at all, everywhere on Earth and at any time of year: must draw, not crash.
  World none; Config c;
  drawScene(a, none, c, 1797947400, findSignals(none, c, 1797947400));
  drawNumbers(a, none, c, 1797947400);
  const Scenario s = cook(RECIPES[3], Lang::En);
  for (double lat = -90; lat <= 90; lat += 45) for (int m = 0; m < 12; m += 3) {
    Config q = s.cfg; q.lat = lat; q.lon = lat * 2;
    const int64_t t = s.now + m * 2629800LL;
    Backdrop k;
    drawScene(a, s.w, q, t, findSignals(s.w, q, t), &k); drawMotion(a, k, 6, Motion::Rain, m); drawMotion(a, k, 6, Motion::Snow, m);
  }
  // Every fixed sentence fits the strip in both languages.
  CHECK(Canvas::width(font_title, Canvas::fit(font_title, std::string(200, 'W'), 380)) <= 380);
  std::string half = Canvas::fit(font_text, "\u00c5\u00c5\u00c5\u00c5\u00c5\u00c5\u00c5\u00c5\u00c5\u00c5", 60);
  CHECK(Canvas::width(font_text, half) <= 60 && half.find('?') == std::string::npos);
  for (int i = 0; i < RECIPE_COUNT; i++) for (Lang l : {Lang::En, Lang::Nb}) {
    const Scenario q = cook(RECIPES[i], l);
    for (auto& x : findSignals(q.w, q.cfg, q.now)) {
      if (Canvas::width(font_title, x.text) > 380) { printf("  too wide: %s\n", x.text.c_str()); CHECK(false); }
      if (Canvas::width(font_text, x.detail) > 380) { printf("  too wide: %s\n", x.detail.c_str()); CHECK(false); }
    }
  }
}

int main(int argc, char** argv) {
  dir = argc > 1 ? argv[1] : "tests/data";
  timeZones(); sky(); parsing(); settings(); attention(); drawing();
  printf("%d checks, %d failed\n", checks, failed);
  return failed != 0;
}
