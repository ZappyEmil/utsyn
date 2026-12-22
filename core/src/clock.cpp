#include "utsyn/clock.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace utsyn {

int64_t daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = unsigned(y - era * 400), doy = (153u * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  return era * 146097 + int64_t(yoe * 365 + yoe / 4 - yoe / 100 + doy) - 719468;
}

static Civil civil(int64_t t) {
  int64_t z = t / 86400, s = t % 86400;
  if (s < 0) { s += 86400; z--; }
  Civil c{};
  c.weekday = int(((z + 4) % 7 + 7) % 7);
  c.hour = int(s / 3600); c.minute = int(s / 60 % 60); c.second = int(s % 60);
  const int64_t z2 = z + 719468, era = (z2 >= 0 ? z2 : z2 - 146096) / 146097;
  const unsigned doe = unsigned(z2 - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
  c.day = int(doy - (153 * mp + 2) / 5 + 1);
  c.month = int(mp < 10 ? mp + 3 : mp - 9);
  c.year = int(yoe + era * 400) + (c.month <= 2);
  c.yday = int(z - daysFromCivil(c.year, 1, 1));
  return c;
}

namespace {
struct Rule { int kind = 0, m = 0, w = 0, d = 0, time = 7200; };   // kind 0 = Mm.w.d, 1 = Jn, 2 = n
struct Tz { int std = 0, dst = 0; bool has = false; Rule on, off; };

int hms(const char*& p) {
  int sign = 1;
  if (*p == '-') { sign = -1; p++; } else if (*p == '+') p++;
  int v[3] = {0, 0, 0};
  for (int i = 0; i < 3; i++) {
    v[i] = int(strtol(p, const_cast<char**>(&p), 10));
    if (*p != ':') break;
    p++;
  }
  return sign * (v[0] * 3600 + v[1] * 60 + v[2]);
}
void name(const char*& p) {
  if (*p == '<') { while (*p && *p != '>') p++; if (*p) p++; }
  else while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) p++;
}
Rule rule(const char*& p) {
  Rule r;
  auto num = [&] { return int(strtol(p, const_cast<char**>(&p), 10)); };
  if (*p == 'M') { p++; r.m = num(); if (*p) p++; r.w = num(); if (*p) p++; r.d = num(); }
  else if (*p == 'J') { p++; r.kind = 1; r.d = num(); }
  else { r.kind = 2; r.d = num(); }
  if (*p == '/') { p++; r.time = hms(p); }
  return r;
}
Tz parse(const std::string& s) {
  Tz z;
  const char* p = s.c_str();
  name(p);
  z.std = -hms(p);
  if (!*p) return z;
  name(p);
  z.has = true;
  z.dst = (*p && *p != ',') ? -hms(p) : z.std + 3600;
  if (*p == ',') { p++; z.on = rule(p); }
  if (*p == ',') { p++; z.off = rule(p); }
  return z;
}
int64_t when(const Rule& r, int year) {   // local wall time as if UTC
  const int64_t jan1 = daysFromCivil(year, 1, 1);
  const bool leap = (year % 4 == 0 && year % 100) || year % 400 == 0;
  if (r.kind == 1) return (jan1 + r.d - 1 + (leap && r.d >= 60)) * 86400 + r.time;
  if (r.kind == 2) return (jan1 + r.d) * 86400 + r.time;
  const int64_t first = daysFromCivil(year, r.m, 1);
  const int64_t len = (r.m == 12 ? daysFromCivil(year + 1, 1, 1) : daysFromCivil(year, r.m + 1, 1)) - first;
  int64_t d = (r.d - (first + 4) % 7 + 7) % 7 + (r.w - 1) * 7;
  while (d >= len) d -= 7;
  return (first + d) * 86400 + r.time;
}
}  // namespace

int offsetAt(const std::string& tz, int64_t t) {
  const Tz z = parse(tz);
  if (!z.has) return z.std;
  const int year = civil(t + z.std).year;
  const int64_t on = when(z.on, year) - z.std, off = when(z.off, year) - z.dst;
  const bool dst = on < off ? (t >= on && t < off) : (t >= on || t < off);
  return dst ? z.dst : z.std;
}

Civil local(const std::string& tz, int64_t t) { return civil(t + offsetAt(tz, t)); }

int64_t localMidnight(const std::string& tz, int64_t t) {
  const Civil c = local(tz, t);
  const int64_t wall = daysFromCivil(c.year, c.month, c.day) * 86400;
  const int64_t guess = wall - offsetAt(tz, t);
  return wall - offsetAt(tz, guess);
}

namespace {
constexpr double RAD = 0.017453292519943295;
double wrap(double d) { d = fmod(d, 360); return d < 0 ? d + 360 : d; }
double S(double d) { return sin(d * RAD); }
double C(double d) { return cos(d * RAD); }
double centuries(int64_t t) { return (double(t) / 86400.0 + 2440587.5 - 2451545.0) / 36525.0; }

SkyPos horizontal(double lon, double latE, double T, int64_t t, double lat, double lng) {
  const double eps = 23.4393 - 0.0130 * T;
  const double ra = atan2(S(lon) * C(eps) - tan(latE * RAD) * S(eps), C(lon)) / RAD;
  const double dec = asin(S(latE) * C(eps) + C(latE) * S(eps) * S(lon)) / RAD;
  const double days = double(t) / 86400.0 + 2440587.5 - 2451545.0;
  const double ha = wrap(280.46061837 + 360.98564736629 * days + lng - ra);
  const double alt = asin(S(lat) * S(dec) + C(lat) * C(dec) * C(ha)) / RAD;
  const double az = wrap(atan2(S(ha), C(ha) * S(lat) - tan(dec * RAD) * C(lat)) / RAD + 180);
  return {alt, az};
}
double sunLongitude(double T) {
  const double M = 357.52911 + 35999.05029 * T;
  return wrap(280.46646 + 36000.76983 * T + (1.914602 - 0.004817 * T) * S(M) + 0.019993 * S(2 * M) + 0.000289 * S(3 * M));
}
void moonEcliptic(double T, double& lon, double& lat) {   // main terms of Meeus ch. 47, about 0.2 degrees
  const double L = 218.3165 + 481267.8813 * T, D = 297.8502 + 445267.1115 * T, M = 357.5291 + 35999.0503 * T;
  const double m = 134.9634 + 477198.8676 * T, F = 93.2721 + 483202.0175 * T;
  lon = wrap(L + 6.289 * S(m) + 1.274 * S(2 * D - m) + 0.658 * S(2 * D) + 0.214 * S(2 * m) - 0.186 * S(M) - 0.114 * S(2 * F)
             + 0.059 * S(2 * D - 2 * m) + 0.057 * S(2 * D - M - m) + 0.053 * S(2 * D + m) + 0.046 * S(2 * D - M) - 0.041 * S(M - m)
             - 0.035 * S(D) - 0.030 * S(M + m));
  lat = 5.128 * S(F) + 0.281 * S(m + F) + 0.278 * S(m - F) + 0.173 * S(2 * D - F) + 0.055 * S(2 * D - m + F) + 0.046 * S(2 * D - m - F);
}
}  // namespace

SkyPos sun(int64_t t, double lat, double lon) {
  const double T = centuries(t);
  return horizontal(sunLongitude(T), 0, T, t, lat, lon);
}
SkyPos moon(int64_t t, double lat, double lon) {
  const double T = centuries(t);
  double a, b;
  moonEcliptic(T, a, b);
  SkyPos p = horizontal(a, b, T, t, lat, lon);
  p.alt -= 0.95 * C(p.alt);   // parallax: the moon is close enough to matter
  return p;
}
double moonPhase(int64_t t) {
  const double T = centuries(t);
  double a, b;
  moonEcliptic(T, a, b);
  return wrap(a - sunLongitude(T)) / 360;
}

namespace {
// The sun crosses the sky quickly but drifts slowly against the stars. Work out the drift exactly at both ends of the span,
// go linearly between them, and only the rotation of the earth is left for each step. Cheap enough for a chip without
// double precision hardware, and within a few seconds of the full calculation.
struct SunArc {
  static constexpr int STEP = 300;
  float ha, haRate, s, sRate, c, cRate, horizon;
  SunArc(int64_t from, int64_t span, double lat, double lng) {
    double h[2], sd[2], cd[2];
    for (int i = 0; i < 2; i++) {
      const int64_t t = from + i * span;
      const double T = centuries(t), l = sunLongitude(T), eps = 23.4393 - 0.0130 * T, days = double(t) / 86400.0 + 2440587.5 - 2451545.0;
      sd[i] = S(eps) * S(l); cd[i] = sqrt(1 - sd[i] * sd[i]);
      h[i] = wrap(280.46061837 + 360.98564736629 * days + lng - atan2(S(l) * C(eps), C(l)) / RAD);
    }
    const double turn = 360.0 * double(span) / 86400;          // the true rate is within a degree of this
    const double go = turn + remainder(h[1] - h[0] - turn, 360), n = double(span) / STEP;
    ha = float(h[0] * RAD); haRate = float(go / n * RAD);
    s = float(S(lat) * sd[0]); sRate = float(S(lat) * (sd[1] - sd[0]) / n);
    c = float(C(lat) * cd[0]); cRate = float(C(lat) * (cd[1] - cd[0]) / n);
    horizon = float(S(-0.833));                                // refraction and the upper edge of the disc
  }
  float above(int i) const { const float f = float(i); return s + sRate * f + (c + cRate * f) * cosf(ha + haRate * f) - horizon; }
};
}  // namespace

int64_t nextSun(int64_t from, double lat, double lon, bool rise, int64_t span) {
  const SunArc arc(from, span, lat, lon);
  float prev = arc.above(0);
  for (int i = 1; i * SunArc::STEP <= span; i++) {
    const float cur = arc.above(i);
    if (rise ? (prev < 0 && cur >= 0) : (prev >= 0 && cur < 0)) return from + i * SunArc::STEP - int64_t(SunArc::STEP * cur / (cur - prev));
    prev = cur;
  }
  return 0;
}
int dayLength(int64_t midnight, double lat, double lon) {
  const SunArc arc(midnight, 86400, lat, lon);
  float prev = arc.above(0), sum = 0;
  for (int i = 1; i <= 86400 / SunArc::STEP; i++) {
    const float cur = arc.above(i);
    if (prev >= 0 && cur >= 0) sum += SunArc::STEP;
    else if (prev >= 0 || cur >= 0) sum += SunArc::STEP * (prev >= 0 ? prev / (prev - cur) : cur / (cur - prev));
    prev = cur;
  }
  return int(lroundf(sum));
}

}  // namespace utsyn
