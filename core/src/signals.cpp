#include "utsyn/signals.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "utsyn/clock.h"

namespace utsyn {
namespace {

template <typename... A>
std::string fmt(const char* f, A... a) {
  char b[200];
  snprintf(b, sizeof b, f, a...);
  return b;
}
const char* pick(Lang l, const char* en, const char* nb) { return l == Lang::Nb ? nb : en; }

const char* const DAYS[2][7] = {{"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"},
                                {"S\u00f8ndag", "Mandag", "Tirsdag", "Onsdag", "Torsdag", "Fredag", "L\u00f8rdag"}};
const char* const MONTHS[2][12] = {
    {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"},
    {"januar", "februar", "mars", "april", "mai", "juni", "juli", "august", "september", "oktober", "november", "desember"}};

// "21" in Norwegian running text, "9 pm" or "21:00" in English.
std::string hourText(const Config& c, int64_t t) {
  const Civil l = local(c.tz, t + 1800);
  if (l.hour == 0) return pick(c.lang, "midnight", "midnatt");
  if (c.clock12) return fmt("%d %s", l.hour % 12 ? l.hour % 12 : 12, l.hour < 12 ? "am" : "pm");
  return c.lang == Lang::Nb ? fmt("%02d", l.hour) : fmt("%02d:00", l.hour);
}
std::string money(const World& w, float v) { return fmt("%.0f %s", v * 100, w.prices.minor.c_str()); }
std::string whenDay(const Config& c, int64_t now, int64_t t) {
  const int d = int((localMidnight(c.tz, t) - localMidnight(c.tz, now) + 43200) / 86400);
  const int h = local(c.tz, t).hour;
  if (d <= 0) return h >= 18 ? pick(c.lang, "tonight", "i kveld") : pick(c.lang, "today", "i dag");
  if (d == 1) return h < 6 ? pick(c.lang, "tonight", "i natt") : pick(c.lang, "tomorrow", "i morgen");
  return pick(c.lang, "later", "senere");
}

// ---------------------------------------------------------------- weather

void precipitation(const World& w, const Config& c, int64_t now, std::vector<Signal>& out) {
  const auto& h = w.weather.hours;
  const Lang l = c.lang;
  int start = -1, end = -1;
  for (int i = 0; i < int(h.size()); i++) {
    if (h[i].t + 3600 <= now || h[i].t > now + 14 * 3600) continue;
    const bool wet = h[i].rain >= 0.15f;
    if (start < 0 && wet) { start = end = i; continue; }
    // A single dry hour does not end a spell.
    if (start >= 0 && wet && i - end <= 2) end = i;
  }
  if (start < 0) return;
  float mm = 0, cm = 0, peak = 0;
  for (int i = start; i <= end; i++) { mm += h[i].rain; cm += h[i].snow; peak = std::max(peak, h[i].rain); }
  if (mm < 0.4f) return;
  const bool snow = cm > 0.4f, on = h[start].t <= now;
  const int64_t stop = h[end].t + 3600;
  Signal s;
  s.id = fmt("wet-%s-%d", snow ? "snow" : "rain", int(localMidnight(c.tz, h[start].t) / 86400));
  const std::string amount = snow ? fmt(pick(l, on ? "About %.0f cm" : "about %.0f cm", on ? "Rundt %.0f cm" : "rundt %.0f cm"), std::max(1.0f, cm)) : fmt(pick(l, "%.0f mm", "%.0f mm"), std::max(1.0f, mm));
  const bool open = h[end].t >= now + 13 * 3600;   // still going at the end of what we look at
  if (on) {
    s.text = open ? pick(l, snow ? "Snow all through the evening" : "Rain for many hours yet", snow ? "Sn\u00f8 i mange timer til" : "Regn i mange timer til")
                  : fmt(pick(l, snow ? "Snow until around %s" : "Rain until around %s", snow ? "Sn\u00f8 til rundt %s" : "Regn til rundt %s"), hourText(c, stop).c_str());
    s.detail = fmt(pick(l, "%s still to come", "%s igjen"), amount.c_str());
  } else {
    s.text = fmt(pick(l, snow ? "Snow from %s" : "Rain from %s", snow ? "Sn\u00f8 fra %s" : "Regn fra %s"), hourText(c, h[start].t).c_str());
    s.text += ", " + amount;
    if (!open) s.detail = fmt(pick(l, "Over by around %s", "Gir seg rundt %s"), hourText(c, stop).c_str());
  }
  const float hrs = std::max(0.0f, float(h[start].t - now) / 3600);
  s.priority = int((snow ? 48 + std::min(22.0f, cm * 2.2f) : 36 + std::min(24.0f, mm * 1.2f + peak * 2)) - hrs * 1.3f);
  out.push_back(s);
}

void cold(const World& w, const Config& c, int64_t now, std::vector<Signal>& out) {
  const Hour* min = nullptr;
  bool above = false;
  for (const Hour& h : w.weather.hours) {
    if (h.t + 3600 <= now || h.t > now + 16 * 3600) continue;
    if (!min || h.temp < min->temp) min = &h;
    if (h.t < now + 3600 && h.temp > 1) above = true;
  }
  if (!min) return;
  const std::string t = tempText(c, min->temp), at = hourText(c, min->t - 1800);
  if (min->temp <= -12) {
    out.push_back({fmt("cold-%d", int(localMidnight(c.tz, min->t) / 86400)), fmt(pick(c.lang, "Bitter cold %s, %s", "Bitende kaldt %s, %s"), whenDay(c, now, min->t).c_str(), t.c_str()),
                   fmt(pick(c.lang, "Coldest around %s", "Kaldest rundt %s"), at.c_str()), 46});
  } else if (above && min->temp <= -0.5f) {
    out.push_back({fmt("frost-%d", int(localMidnight(c.tz, min->t) / 86400)), fmt(pick(c.lang, "Freezing %s, %s", "Frost %s, %s"), whenDay(c, now, min->t).c_str(), t.c_str()),
                   pick(c.lang, "Expect ice on roads and windscreens", "Regn med is p\u00e5 vei og bilruter"), 40});
  }
}

void wind(const World& w, const Config& c, int64_t now, std::vector<Signal>& out) {
  const Hour* max = nullptr;
  for (const Hour& h : w.weather.hours)
    if (h.t + 3600 > now && h.t < now + 12 * 3600 && (!max || h.wind > max->wind)) max = &h;
  if (!max || max->wind < 10.8f) return;
  const bool gale = max->wind >= 17.2f;
  out.push_back({fmt("wind-%d", int(localMidnight(c.tz, max->t) / 86400)),
                 fmt(pick(c.lang, gale ? "Gale around %s, %.0f m/s" : "Strong wind around %s, %.0f m/s", gale ? "Kuling rundt %s, %.0f m/s" : "Sterk vind rundt %s, %.0f m/s"), hourText(c, max->t - 1800).c_str(), max->wind),
                 "", gale ? 62 : 42});
}

// ---------------------------------------------------------------- the rest of the world

void trains(const World& w, const Config& c, int64_t now, std::vector<Signal>& out) {
  bool home = false;
  if (c.stopA.empty() || !commuteWindow(c, now, home) || now - w.trips.fetched > 1200 || w.trips.homeward != home) return;
  const std::string to = home ? c.stopAName : c.stopBName;
  const int walk = home ? 0 : c.walk;
  const Trip* go = nullptr;
  const Trip* after = nullptr;
  bool catchable = false;   // is there a running departure before the cancelled one?
  for (const Trip& t : w.trips.list) {
    if (t.cancelled) {
      if (t.aimed > now && t.aimed < now + 5400)
        out.push_back({fmt("cancel-%lld", (long long)t.aimed), fmt(pick(c.lang, "%s to %s is cancelled", "%s til %s er innstilt"), clockText(c, t.aimed).c_str(), to.c_str()), "", catchable ? 44 : 88});
      continue;
    }
    if (t.expected < now + walk * 60) continue;
    catchable = true;
    if (!go) go = &t; else if (!after) after = &t;
  }
  if (!go) return;
  const int mins = int(go->expected / 60 - now / 60), late = int((go->expected - go->aimed + 30) / 60), leave = mins - walk;
  Signal s;
  s.id = fmt("trip-%lld", (long long)go->aimed);
  s.text = fmt(pick(c.lang, "%s to %s", "%s til %s"), clockText(c, go->expected).c_str(), to.c_str());
  if (go->bus) s.text += pick(c.lang, " by bus", " med buss");
  else if (!go->track.empty()) s.text += fmt(pick(c.lang, ", track %s", ", spor %s"), go->track.c_str());
  if (late >= 2) s.detail = fmt(pick(c.lang, "%d min late. ", "%d min forsinket. "), late);
  if (!home && leave <= 45) s.detail += leave <= 0 ? pick(c.lang, "Leave now", "G\u00e5 n\u00e5") : fmt(pick(c.lang, "Leave in %d min", "G\u00e5 om %d min"), leave);
  else s.detail += fmt(pick(c.lang, "In %d min", "Om %d min"), mins);
  if (after) s.detail += fmt(pick(c.lang, ". Next %s", ". Neste %s"), clockText(c, after->expected).c_str());
  s.priority = std::min(90, (late >= 3 || go->bus ? 74 : 58) + (leave <= 15 ? 18 : leave <= 30 ? 8 : 0));
  if (mins > 75) s.priority = 24;
  out.push_back(s);
}

void power(const World& w, const Config& c, int64_t now, std::vector<Signal>& out) {
  std::vector<Price> v;
  for (const Price& p : w.prices.hours) if (p.t + 3600 > now && p.t < now + 20 * 3600) v.push_back(p);
  if (v.size() < 6) return;
  float mean = 0;
  for (const Price& p : v) mean += p.v;
  mean /= v.size();
  if (mean < 0.02f) return;
  // Cheapest three hours in a row, and whether we are standing on a peak.
  size_t best = 0;
  float low = 1e9f;
  for (size_t i = 0; i + 3 <= v.size(); i++) {
    const float s = (v[i].v + v[i + 1].v + v[i + 2].v) / 3;
    if (s < low - 0.001f) { low = s; best = i; }
  }
  const std::string from = hourText(c, v[best].t), to = hourText(c, v[best].t + 3 * 3600);
  if (v[0].v > mean * 1.3f && v[0].v - low > 0.25f) {
    size_t e = 0;
    while (e < v.size() && v[e].v > mean * 1.15f) e++;
    out.push_back({fmt("dear-%lld", (long long)(v[e ? e - 1 : 0].t)), fmt(pick(c.lang, "Power is dear until %s", "Dyr str\u00f8m til %s"), hourText(c, v[e ? e - 1 : 0].t + 3600).c_str()),
                   fmt(pick(c.lang, "%s now. %s between %s and %s", "%s n\u00e5. %s mellom %s og %s"), money(w, v[0].v).c_str(), money(w, low).c_str(), from.c_str(), to.c_str()), 38});
  } else if (low < mean * 0.8f && mean - low > 0.12f) {
    const bool on = v[best].t <= now;
    out.push_back({fmt("cheap-%lld", (long long)v[best].t), on ? fmt(pick(c.lang, "Cheap power until %s", "Billig str\u00f8m til %s"), to.c_str())
                                                               : fmt(pick(c.lang, "Cheapest power %s\u2013%s", "Billigst str\u00f8m %s\u2013%s"), from.c_str(), to.c_str()),
                   fmt(pick(c.lang, "%s, against %s on average", "%s, mot %s i snitt"), money(w, low).c_str(), money(w, mean).c_str()), 30});
  }
}

void northernLights(const World& w, const Config& c, int64_t now, std::vector<Signal>& out) {
  if (!c.located || now - w.aurora.fetched > 12 * 3600) return;
  const double r = 0.0174532925, pl = 80.8 * r, po = -72.8 * r, a = c.lat * r, o = c.lon * r;
  const double mag = fabs(asin(sin(a) * sin(pl) + cos(a) * cos(pl) * cos(o - po)) / r);
  const float need = std::max(2.0f, float((67 - mag) / 2 + 0.5));
  const Hour* best = nullptr;
  float kp = 0;
  for (const Hour& h : w.weather.hours) {
    if (h.t + 3600 <= now || h.t > now + 14 * 3600 || h.cloud > 45 || sun(h.t + 1800, c.lat, c.lon).alt > -9) continue;
    for (const Kp& q : w.aurora.list)
      if (h.t >= q.t && h.t < q.t + 10800 && q.kp >= need && q.kp > kp) { kp = q.kp; best = &h; }
  }
  if (!best) return;
  out.push_back({fmt("aurora-%d", int(localMidnight(c.tz, now) / 86400)), fmt(pick(c.lang, "Aurora possible around %s", "Mulig nordlys rundt %s"), hourText(c, best->t).c_str()),
                 fmt(pick(c.lang, "Kp %.0f and clear sky. Look north.", "Kp %.0f og klar himmel. Se mot nord."), kp), 52});
}

}  // namespace

// ---------------------------------------------------------------- shared text

std::string clockText(const Config& c, int64_t t) {
  const Civil l = local(c.tz, t);
  return c.clock12 ? fmt("%d:%02d", l.hour % 12 ? l.hour % 12 : 12, l.minute) : fmt("%02d:%02d", l.hour, l.minute);
}
std::string dateText(const Config& c, int64_t t) {
  const Civil l = local(c.tz, t);
  const int i = c.lang == Lang::Nb;
  return i ? fmt("%s %d. %s", DAYS[i][l.weekday], l.day, MONTHS[i][l.month - 1]) : fmt("%s %d %s", DAYS[i][l.weekday], l.day, MONTHS[i][l.month - 1]);
}
std::string tempText(const Config& c, float v) {
  const int n = int(lroundf(c.fahrenheit ? v * 1.8f + 32 : v));
  return fmt(n < 0 ? "\u2212%d\u00b0" : "%d\u00b0", abs(n));
}
std::string conditionText(Lang l, int k) {
  static const struct { int max; const char *en, *nb; } T[] = {
      {0, "Clear", "Klart"}, {1, "Mostly clear", "Lettskyet"}, {2, "Partly cloudy", "Delvis skyet"}, {3, "Overcast", "Overskyet"},
      {48, "Fog", "T\u00e5ke"}, {57, "Drizzle", "Yr"}, {61, "Light rain", "Lett regn"}, {63, "Rain", "Regn"}, {65, "Heavy rain", "Kraftig regn"},
      {67, "Freezing rain", "Underkj\u00f8lt regn"}, {71, "Light snow", "Lett sn\u00f8"}, {73, "Snow", "Sn\u00f8"}, {77, "Heavy snow", "Kraftig sn\u00f8"},
      {82, "Showers", "Regnbyger"}, {86, "Snow showers", "Sn\u00f8byger"}, {99, "Thunder", "Torden"}};
  for (auto& t : T) if (k <= t.max) return l == Lang::Nb ? t.nb : t.en;
  return "";
}

bool commuteWindow(const Config& c, int64_t now, bool& homeward) {
  const Civil l = local(c.tz, now);
  homeward = false;
  if (l.weekday == 0 || l.weekday == 6) return false;
  if (l.hour >= c.outFrom && l.hour < c.outTo) return true;
  if (l.hour >= c.backFrom && l.hour < c.backTo) { homeward = true; return true; }
  return false;
}

std::string almanac(const Config& c, int64_t now) {
  if (!c.located) return c.lang == Lang::Nb ? "Velger sted \u2026" : "Finding your place \u2026";
  const Lang l = c.lang;
  const int64_t mid = localMidnight(c.tz, now), next = localMidnight(c.tz, mid + 129600);
  const int64_t set = nextSun(now, c.lat, c.lon, false), rise = nextSun(now, c.lat, c.lon, true);
  const int len = dayLength(mid, c.lat, c.lon), d = dayLength(next, c.lat, c.lon) - len;
  if (len == 0) return pick(l, "Polar night. The sun stays below the horizon.", "M\u00f8rketid. Sola holder seg under horisonten.");
  if (len >= 86390) return pick(l, "Midnight sun. It never sets today.", "Midnattssol. Den g\u00e5r ikke ned i dag.");
  std::string s;
  if (set && (!rise || set < rise)) s = fmt(pick(l, "Sunset %s", "Sola g\u00e5r ned %s"), clockText(c, set).c_str());
  else if (rise) s = fmt(pick(l, "Sunrise %s", "Sola st\u00e5r opp %s"), clockText(c, rise).c_str());
  const int a = abs(d);
  const std::string amount = a >= 50 ? fmt("%d min", (a + 30) / 60) : fmt(pick(l, "%d sec", "%d sek"), a);
  if (a < 3) s += pick(l, ". The days are turning.", ". N\u00e5 snur det.");
  else s += fmt(pick(l, d > 0 ? ". Tomorrow is %s longer." : ". Tomorrow is %s shorter.", d > 0 ? ". I morgen er %s lengre." : ". I morgen er %s kortere."), amount.c_str());
  return s;
}

std::vector<Signal> findSignals(const World& w, const Config& c, int64_t now) {
  std::vector<Signal> out;
  for (const Note& n : w.notes)
    if (n.until > now) out.push_back({"note-" + n.id, n.text, n.detail, n.priority});
  if (now - w.warnings.fetched < 6 * 3600)
    for (const Warning& a : w.warnings.list)
      if (a.until > now && a.from < now + 18 * 3600)
        out.push_back({fmt("warn-%lld-", (long long)a.from) + a.text.substr(0, 12), a.text,
                       a.from > now ? fmt(pick(c.lang, "From %s", "Fra %s"), hourText(c, a.from).c_str()) : fmt(pick(c.lang, "Until %s", "Til %s"), hourText(c, a.until).c_str()),
                       a.level >= 3 ? 95 : a.level == 2 ? 80 : 55});
  int down = 0;
  std::string names;
  int64_t since = 0;
  for (const Watch& x : w.watches) if (x.down) { down++; names += (names.empty() ? "" : ", ") + x.name; since = since ? std::min(since, x.since) : x.since; }
  if (down) {
    const bool all = down == int(w.watches.size()) && down > 2;
    out.push_back({"watch-" + names, all ? pick(c.lang, "Nothing at home is answering", "Ingenting hjemme svarer")
                                         : names + (down > 1 ? pick(c.lang, " are down", " er nede") : pick(c.lang, " is down", " er nede")),
                   fmt(pick(c.lang, "Since %s", "Siden %s"), clockText(c, since).c_str()), 78});
  }
  if (w.weather.fetched && now - w.weather.fetched < 6 * 3600) {
    precipitation(w, c, now, out); cold(w, c, now, out); wind(w, c, now, out);
    northernLights(w, c, now, out);
  } else if (w.weather.fetched) {
    out.push_back({"stale", pick(c.lang, "No forecast right now", "Mangler v\u00e6rmelding"), fmt(pick(c.lang, "Last update %s", "Sist oppdatert %s"), clockText(c, w.weather.fetched).c_str()), 34});
  }
  trains(w, c, now, out);
  power(w, c, now, out);
  if (w.battery >= 0 && w.battery <= 10) out.push_back({"battery", pick(c.lang, "Battery almost empty", "Batteriet er nesten tomt"), "", 70});
  std::stable_sort(out.begin(), out.end(), [](const Signal& a, const Signal& b) { return a.priority > b.priority; });
  return out;
}

}  // namespace utsyn
