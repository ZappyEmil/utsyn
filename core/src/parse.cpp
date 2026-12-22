#include "utsyn/parse.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "../third_party/cJSON.h"
#include "utsyn/clock.h"

namespace utsyn {
namespace {

using Doc = std::unique_ptr<cJSON, void (*)(cJSON*)>;
Doc read(const std::string& s) { return Doc(cJSON_ParseWithLength(s.data(), s.size()), cJSON_Delete); }
const cJSON* at(const cJSON* o, const char* k) { return o ? cJSON_GetObjectItemCaseSensitive(o, k) : nullptr; }
double num(const cJSON* o, const char* k, double d = 0) { const cJSON* v = at(o, k); return cJSON_IsNumber(v) ? v->valuedouble : d; }
std::string str(const cJSON* o, const char* k) { const cJSON* v = at(o, k); return cJSON_IsString(v) ? v->valuestring : ""; }
bool flag(const cJSON* o, const char* k, bool d) { const cJSON* v = at(o, k); return cJSON_IsBool(v) ? cJSON_IsTrue(v) : d; }
double item(const cJSON* a, int i) { const cJSON* v = a ? cJSON_GetArrayItem(a, i) : nullptr; return cJSON_IsNumber(v) ? v->valuedouble : 0; }
std::string clip(std::string s, size_t n) {
  if (s.size() > n) { s.resize(n); while (!s.empty() && (s.back() & 0xC0) == 0x80) s.pop_back(); if (!s.empty() && (uint8_t)s.back() >= 0xC0) s.pop_back(); }
  for (char& c : s) if (uint8_t(c) < 32) c = ' ';
  return s;
}

}  // namespace

int64_t isoTime(const char* s) {
  int y, mo, d, h = 0, mi = 0, se = 0, n = 0;
  if (!s || sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d%n", &y, &mo, &d, &h, &mi, &se, &n) < 6) return 0;
  if (mo < 1 || mo > 12 || d < 1 || d > 31) return 0;
  int off = 0, oh = 0, om = 0;
  const char* p = s + n;
  if (*p == '.') { p++; while (*p >= '0' && *p <= '9') p++; }
  if ((*p == '+' || *p == '-') && sscanf(p + 1, "%2d:%2d", &oh, &om) >= 1) off = (oh * 3600 + om * 60) * (*p == '-' ? -1 : 1);
  return daysFromCivil(y, mo, d) * 86400 + h * 3600 + mi * 60 + se - off;
}

std::string urlEncode(const std::string& s) {
  std::string o;
  char b[4];
  for (unsigned char c : s) {
    if (isalnum(c) || strchr("-_.~", c)) o += char(c);
    else { snprintf(b, sizeof b, "%%%02X", c); o += b; }
  }
  return o;
}

// ---------------------------------------------------------------- where the data lives

std::string placeUrl(const Config& c) {
  // "Hamar, NO" narrows the search to a country.
  std::string name = c.place, cc;
  const size_t k = name.rfind(',');
  if (k != std::string::npos) {
    cc = name.substr(k + 1); name.resize(k);
    cc.erase(0, cc.find_first_not_of(' ')); while (!cc.empty() && cc.back() == ' ') cc.pop_back();
    if (cc.size() != 2) cc.clear();
    for (char& ch : cc) ch = char(toupper((unsigned char)ch));
  }
  return "https://geocoding-api.open-meteo.com/v1/search?count=1&name=" + urlEncode(name) + (cc.empty() ? "" : "&countryCode=" + urlEncode(cc));
}
std::string weatherUrl(const Config& c) {
  char b[420];
  snprintf(b, sizeof b, "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f&current=temperature_2m,weather_code,wind_speed_10m"
           "&hourly=temperature_2m,precipitation,snowfall,wind_speed_10m,cloud_cover,snow_depth&wind_speed_unit=ms&timeformat=unixtime&past_hours=3&forecast_hours=30", c.lat, c.lon);
  return b;
}
std::string pricesUrl(const Config& c, int64_t day) {
  const std::string& a = c.priceArea;
  if (a.size() != 3) return "";
  const char* host = a[0] == 'N' ? "www.hvakosterstrommen.no" : a[0] == 'S' ? "www.elprisetjustnu.se" : a[0] == 'D' ? "www.elprisenligenu.dk" : nullptr;
  if (!host) return "";
  const Civil l = local(posixTz("Europe/Oslo"), day);
  char b[120];
  snprintf(b, sizeof b, "https://%s/api/v1/prices/%d/%02d-%02d_%s.json", host, l.year, l.month, l.day, a.c_str());
  return b;
}
std::string tripsQuery(const Config& c, bool homeward) {
  const std::string& from = homeward ? c.stopB : c.stopA;
  const std::string& to = homeward ? c.stopA : c.stopB;
  return "{\"query\":\"{trip(from:{place:\\\"" + from + "\\\"},to:{place:\\\"" + to +
         "\\\"},numTripPatterns:5,searchWindow:360,includeRealtimeCancellations:true,modes:{transportModes:[{transportMode:rail},{transportMode:metro},{transportMode:tram},{transportMode:bus}]})"
         "{tripPatterns{legs{mode aimedStartTime expectedStartTime expectedEndTime fromEstimatedCall{cancellation quay{publicCode}} line{publicCode}}}}}\"}";
}
std::string warningsUrl(const Config& c) {
  if (c.country != "NO") return "";
  char b[140];
  snprintf(b, sizeof b, "https://api.met.no/weatherapi/metalerts/2.0/current.json?lat=%.2f&lon=%.2f&lang=%s", c.lat, c.lon, c.lang == Lang::Nb ? "no" : "en");
  return b;
}

// ---------------------------------------------------------------- readers

bool parsePlace(const std::string& json, Config& c) {
  Doc d = read(json);
  const cJSON* r = cJSON_GetArrayItem(at(d.get(), "results"), 0);
  const char* tz = r ? posixTz(str(r, "timezone")) : nullptr;
  if (!r || !cJSON_IsNumber(at(r, "latitude")) || !tz) return false;
  c.lat = num(r, "latitude"); c.lon = num(r, "longitude");
  c.placeName = str(r, "name"); c.country = str(r, "country_code"); c.tz = tz;
  c.located = true;
  return true;
}

bool parseWeather(const std::string& json, int64_t now, Weather& out) {
  Doc d = read(json);
  const cJSON *cur = at(d.get(), "current"), *h = at(d.get(), "hourly"), *t = at(h, "time");
  const int n = cJSON_GetArraySize(t);
  if (!cur || n < 12 || !cJSON_IsNumber(at(cur, "temperature_2m"))) return false;
  Weather w;
  w.fetched = now;
  w.temp = float(num(cur, "temperature_2m")); w.wind = float(num(cur, "wind_speed_10m")); w.code = int(num(cur, "weather_code"));
  const cJSON *T = at(h, "temperature_2m"), *R = at(h, "precipitation"), *S = at(h, "snowfall"), *V = at(h, "wind_speed_10m"), *C = at(h, "cloud_cover"), *D = at(h, "snow_depth");
  for (int i = 0; i < n && i < 72; i++) {
    if (!cJSON_IsNumber(cJSON_GetArrayItem(T, i))) continue;
    w.hours.push_back({int64_t(item(t, i)), float(item(T, i)), float(item(R, i)), float(item(S, i)), float(item(V, i)), float(item(C, i)), float(item(D, i))});
  }
  if (w.hours.size() < 12) return false;
  out = w;
  return true;
}

bool parsePrices(const std::string& json, const std::string& area, Prices& out, bool append) {
  Doc d = read(json);
  if (!cJSON_IsArray(d.get()) || area.size() != 3) return false;
  const char* key = area[0] == 'N' ? "NOK_per_kWh" : area[0] == 'S' ? "SEK_per_kWh" : "DKK_per_kWh";
  // Spot price with VAT, as on the bill. Northern Norway pays none.
  const float vat = area == "NO4" ? 1.0f : 1.25f;
  std::vector<Price> v;
  std::vector<int> n;
  const cJSON* e;
  cJSON_ArrayForEach(e, d.get()) {
    const int64_t t = isoTime(str(e, "time_start").c_str());
    if (!t || !cJSON_IsNumber(at(e, key))) return false;
    const int64_t hour = t - t % 3600;                       // quarters become hourly means
    if (v.empty() || v.back().t != hour) { v.push_back({hour, 0}); n.push_back(0); }
    v.back().v += float(num(e, key)) * vat; n.back()++;
  }
  if (v.empty()) return false;
  for (size_t i = 0; i < v.size(); i++) v[i].v /= n[i];
  if (!append) out.hours.clear();
  for (const Price& p : v) if (out.hours.empty() || p.t > out.hours.back().t) out.hours.push_back(p);
  out.minor = area[0] == 'S' ? "\u00f6re" : "\u00f8re";
  return true;
}

bool parseTrips(const std::string& json, int64_t now, bool homeward, Trips& out) {
  Doc d = read(json);
  const cJSON* ps = at(at(at(d.get(), "data"), "trip"), "tripPatterns");
  if (!cJSON_IsArray(ps)) return false;
  Trips r;
  r.fetched = now; r.homeward = homeward;
  const cJSON* p;
  cJSON_ArrayForEach(p, ps) {
    Trip t;
    const cJSON* leg;
    cJSON_ArrayForEach(leg, at(p, "legs")) {
      const std::string mode = str(leg, "mode");
      if (mode == "foot") continue;
      const cJSON* call = at(leg, "fromEstimatedCall");
      if (!t.aimed) {
        t.aimed = isoTime(str(leg, "aimedStartTime").c_str()); t.expected = isoTime(str(leg, "expectedStartTime").c_str());
        t.line = clip(str(at(leg, "line"), "publicCode"), 8); t.track = clip(str(at(call, "quay"), "publicCode"), 4);
        t.bus = mode == "bus" || mode == "coach";
      }
      t.cancelled |= flag(call, "cancellation", false);
      t.arrive = isoTime(str(leg, "expectedEndTime").c_str());
    }
    if (t.aimed && t.expected) r.list.push_back(t);
  }
  std::sort(r.list.begin(), r.list.end(), [](const Trip& a, const Trip& b) { return a.expected < b.expected; });
  out = r;
  return true;
}

bool parseStop(const std::string& json, std::string& id, std::string& name) {
  Doc d = read(json);
  const cJSON* p = at(cJSON_GetArrayItem(at(d.get(), "features"), 0), "properties");
  const std::string i = str(p, "id");
  if (i.compare(0, 14, "NSR:StopPlace:") || i.find_first_not_of("0123456789", 14) != std::string::npos) return false;
  id = i;
  name = clip(str(p, "name"), 40);
  // "Hamar stasjon" reads better as "Hamar" on a small screen.
  if (const size_t k = name.find(" stasjon"); k != std::string::npos) name.resize(k);
  return true;
}

bool parseAurora(const std::string& json, int64_t now, Aurora& out) {
  Doc d = read(json);
  if (!cJSON_IsArray(d.get())) return false;
  Aurora a;
  a.fetched = now;
  const cJSON* e;
  cJSON_ArrayForEach(e, d.get()) {
    const int64_t t = isoTime(str(e, "time_tag").c_str());
    if (t > now - 10800 && t < now + 36 * 3600) a.list.push_back({t, float(num(e, "kp"))});
  }
  if (a.list.empty()) return false;
  out = a;
  return true;
}

bool parseWarnings(const std::string& json, int64_t now, Warnings& out) {
  Doc d = read(json);
  const cJSON* fs = at(d.get(), "features");
  if (!cJSON_IsArray(fs)) return false;
  Warnings w;
  w.fetched = now;
  const cJSON* f;
  cJSON_ArrayForEach(f, fs) {
    const cJSON *p = at(f, "properties"), *iv = at(at(f, "when"), "interval");
    const cJSON *a = cJSON_GetArrayItem(iv, 0), *b = cJSON_GetArrayItem(iv, 1);
    if (str(p, "geographicDomain") == "marine") continue;      // warnings for boats, not for the house
    Warning x;
    x.text = clip(str(p, "eventAwarenessName"), 60);
    const std::string col = str(p, "riskMatrixColor");
    x.level = col == "Red" ? 3 : col == "Orange" ? 2 : 1;
    x.from = cJSON_IsString(a) ? isoTime(a->valuestring) : now;
    x.until = cJSON_IsString(b) ? isoTime(b->valuestring) : 0;
    if (!x.text.empty() && x.until > now) w.list.push_back(x);
  }
  out = w;
  return true;
}

bool parseNote(const std::string& json, int64_t now, Note& out) {
  Doc d = read(json);
  Note n;
  n.id = clip(str(d.get(), "id"), 32); n.text = clip(str(d.get(), "text"), 120); n.detail = clip(str(d.get(), "detail"), 160);
  if (n.id.empty()) n.id = "note";
  n.priority = std::max(0, std::min(100, int(num(d.get(), "priority", 60))));
  n.until = now + int64_t(std::max(0.0, std::min(10080.0, num(d.get(), "minutes", 60))) * 60);
  if (n.text.empty()) n.until = 0;                            // empty text clears the note
  if (!cJSON_IsObject(d.get())) return false;
  out = n;
  return true;
}

std::vector<std::pair<std::string, std::string>> watchList(const std::string& text) {
  std::vector<std::pair<std::string, std::string>> v;
  auto trim = [](std::string s) {
    const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
  };
  for (size_t i = 0; i < text.size() && v.size() < 16;) {
    const size_t e = std::min(text.find('\n', i), text.size());
    const std::string l = text.substr(i, e - i);
    const size_t k = l.find('|');
    if (k != std::string::npos) {
      const std::string n = clip(trim(l.substr(0, k)), 24), u = trim(l.substr(k + 1));
      if (!n.empty() && (!u.compare(0, 7, "http://") || !u.compare(0, 8, "https://"))) v.push_back({n, u});
    }
    i = e + 1;
  }
  return v;
}

// ---------------------------------------------------------------- settings

std::string saveConfig(const Config& c) {
  Doc d(cJSON_CreateObject(), cJSON_Delete);
  cJSON* o = d.get();
  auto S = [&](const char* k, const std::string& v) { cJSON_AddStringToObject(o, k, v.c_str()); };
  auto N = [&](const char* k, double v) { cJSON_AddNumberToObject(o, k, v); };
  auto B = [&](const char* k, bool v) { cJSON_AddBoolToObject(o, k, v); };
  S("place", c.place); S("placeName", c.placeName); S("country", c.country); S("tz", c.tz);
  N("lat", c.lat); N("lon", c.lon); B("located", c.located);
  S("lang", c.lang == Lang::Nb ? "nb" : "en"); B("fahrenheit", c.fahrenheit); B("clock12", c.clock12);
  B("motion", c.motion); B("saver", c.saver); S("priceArea", c.priceArea);
  S("stopA", c.stopA); S("stopB", c.stopB); S("stopAName", c.stopAName); S("stopBName", c.stopBName);
  N("outFrom", c.outFrom); N("outTo", c.outTo); N("backFrom", c.backFrom); N("backTo", c.backTo); N("walk", c.walk);
  S("watch", c.watch); N("tempOffset", c.tempOffset);
  char* s = cJSON_PrintUnformatted(o);
  std::string r = s ? s : "{}";
  cJSON_free(s);
  return r;
}

bool loadConfig(const std::string& json, Config& c) {   // fields that are absent keep their value
  Doc d = read(json);
  const cJSON* o = d.get();
  if (!cJSON_IsObject(o)) return false;
  auto S = [&](const char* k, std::string& v, size_t max) { if (cJSON_IsString(at(o, k))) v = str(o, k).substr(0, max); };
  auto I = [&](const char* k, int& v, int a, int b) { if (cJSON_IsNumber(at(o, k))) v = std::max(a, std::min(b, int(num(o, k)))); };
  S("place", c.place, 60); S("placeName", c.placeName, 60); S("country", c.country, 2); S("tz", c.tz, 48);
  c.lat = num(o, "lat", c.lat); c.lon = num(o, "lon", c.lon); c.located = flag(o, "located", c.located);
  if (cJSON_IsString(at(o, "lang"))) c.lang = str(o, "lang") == "nb" ? Lang::Nb : Lang::En;
  c.fahrenheit = flag(o, "fahrenheit", c.fahrenheit); c.clock12 = flag(o, "clock12", c.clock12);
  c.motion = flag(o, "motion", c.motion); c.saver = flag(o, "saver", c.saver);
  S("priceArea", c.priceArea, 3);
  auto stop = [&](const char* k, std::string& v) {   // goes into a query, so nothing but a stop id gets through
    if (!cJSON_IsString(at(o, k))) return;
    const std::string s = str(o, k);
    v = s.compare(0, 14, "NSR:StopPlace:") || s.size() > 30 || s.size() < 15 || s.find_first_not_of("0123456789", 14) != std::string::npos ? "" : s;
  };
  stop("stopA", c.stopA); stop("stopB", c.stopB); S("stopAName", c.stopAName, 40); S("stopBName", c.stopBName, 40);
  I("outFrom", c.outFrom, 0, 24); I("outTo", c.outTo, 0, 24); I("backFrom", c.backFrom, 0, 24); I("backTo", c.backTo, 0, 24); I("walk", c.walk, 0, 90);
  S("watch", c.watch, 1500);
  c.tempOffset = float(std::max(-15.0, std::min(15.0, num(o, "tempOffset", c.tempOffset))));
  return true;
}

}  // namespace utsyn
