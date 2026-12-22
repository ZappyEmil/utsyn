#include "utsyn/scene.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace utsyn {
namespace {

// ---------------------------------------------------------------- small maths

float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
float mix(float a, float b, float t) { return a + (b - a) * t; }
float smooth(float a, float b, float v) { const float t = clamp01((v - a) / (b - a)); return t * t * (3 - 2 * t); }

int down(float v) { const int i = int(v); return i - (v < float(i)); }   // floorf, without the function call

uint32_t hash(int x, int y) {
  uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return h ^ (h >> 16);
}
float rnd(int x, int y) { return float(hash(x, y) & 0xFFFF) / 65536.0f; }
float noise(float x, float y) {
  const int xi = down(x), yi = down(y);
  float u = x - xi, v = y - yi;
  u = u * u * (3 - 2 * u); v = v * v * (3 - 2 * v);
  return mix(mix(rnd(xi, yi), rnd(xi + 1, yi), u), mix(rnd(xi, yi + 1), rnd(xi + 1, yi + 1), u), v);
}

// Marks keep a one pixel border of the ground colour so they read on any texture. `n`: dark ground.
void flake(Canvas& c, int x, int y, int kind, bool n) {
  static const int8_t P[4][5][2] = {{{0, 0}, {1, 0}, {0, 1}, {1, 1}, {0, 0}}, {{0, 0}, {-1, 0}, {1, 0}, {0, -1}, {0, 1}}, {{0, 0}, {1, 0}, {0, 0}, {0, 0}, {0, 0}}, {{0, 0}, {0, 0}, {0, 1}, {1, 0}, {1, 1}}};
  for (auto& p : P[kind]) for (int v = -1; v < 2; v++) for (int u = -1; u < 2; u++) c.set(x + p[0] + u, y + p[1] + v, n);
  for (auto& p : P[kind]) c.set(x + p[0], y + p[1], !n);
}
void streak(Canvas& c, int x, int y, float wind, bool n) {
  const float lean = std::min(0.9f, wind * 0.07f);
  for (int i = 0; i < 7; i++) { const int px = x + int(lroundf(i * lean)); c.set(px - 1, y + i, n); c.set(px + 1, y + i, n); }
  for (int i = 0; i < 7; i++) c.set(x + int(lroundf(i * lean)), y + i, !n);
}

// ---------------------------------------------------------------- geometry

constexpr int RIDGE_HI = 146, RIDGE_LO = 192;
constexpr int GROUND = 211;          // average top of the foreground hill
constexpr int RULER = 243;           // top of the time ruler

struct Column {                      // everything that varies along the time axis
  float night;                       // 0 day .. 1 night
  float glow;                        // twilight near the horizon
  float temp, rain, snow, wind, cloud, depth;
  float ridge, back, ground;
  bool data;
};

struct Scene {
  Canvas& c;
  const World& w;
  const Config& cfg;
  int64_t now;
  Column col[W];
  float tmin = 0, tmax = 0;
  int xmin = -1, xmax = -1;

  int64_t timeAt(float x) const { return now + int64_t((x - NOW_X) / PX_PER_HOUR * 3600); }
  float xOf(int64_t t) const { return NOW_X + float(t - now) / 3600.0f * PX_PER_HOUR; }

  static bool dark(const void* s, int x, int) {
    return static_cast<const Scene*>(s)->col[std::max(0, std::min(W - 1, x))].night > 0.5f;
  }

  Scene(Canvas& c_, const World& w_, const Config& cfg_, int64_t now_) : c(c_), w(w_), cfg(cfg_), now(now_) {
    build();
  }

  void build() {
    const auto& hs = w.weather.hours;
    for (int x = 0; x < W; x++) {
      Column& k = col[x];
      k = Column{};
      const int64_t t = timeAt(x);
      // Interpolate the forecast between hours.
      for (size_t i = 0; i + 1 < hs.size(); i++) {
        if (t < hs[i].t || t >= hs[i + 1].t) continue;
        const float f = float(t - hs[i].t) / float(hs[i + 1].t - hs[i].t);
        const Hour &a = hs[i], &b = hs[i + 1];
        k.temp = mix(a.temp, b.temp, f * f * (3 - 2 * f));
        k.rain = a.rain; k.snow = a.snow;
        k.wind = mix(a.wind, b.wind, f); k.cloud = mix(a.cloud, b.cloud, f); k.depth = mix(a.depth, b.depth, f);
        k.data = true;
        break;
      }
    }
    // The sun moves slowly; sample every 8 columns and interpolate.
    float alts[W / 8 + 2];
    for (int i = 0; i < W / 8 + 2; i++) alts[i] = cfg.located ? float(sun(timeAt(i * 8), cfg.lat, cfg.lon).alt) : 30.0f;
    for (int x = 0; x < W; x++) {
      const float a = mix(alts[x / 8], alts[x / 8 + 1], (x % 8) / 8.0f);
      col[x].night = smooth(3.0f, -11.0f, a);
      col[x].glow = smooth(-14.0f, -3.0f, a) * smooth(8.0f, 0.0f, a);
    }
    // Past the end of the data, hold the last value so the ridge stays whole.
    int first = -1, last = -1;
    for (int x = 0; x < W; x++) if (col[x].data) { if (first < 0) first = x; last = x; }
    if (first >= 0) {
      for (int x = 0; x < first; x++) { const Column k = col[x]; col[x] = col[first]; col[x].night = k.night; col[x].glow = k.glow; }
      for (int x = last + 1; x < W; x++) { const Column k = col[x]; col[x] = col[last]; col[x].night = k.night; col[x].glow = k.glow; }
      for (int x = NOW_X; x < W; x++) {
        if (xmin < 0 || col[x].temp < tmin) { tmin = col[x].temp; xmin = x; }
        if (xmax < 0 || col[x].temp > tmax) { tmax = col[x].temp; xmax = x; }
      }
    }
    const float span = std::max(8.0f, tmax - tmin), mid = (tmax + tmin) / 2;
    const int seed = int(cfg.lat * 97 + cfg.lon * 131);
    const float drift = float(now % (86400 * 365)) / 3600.0f * PX_PER_HOUR;   // terrain scrolls with time
    for (int x = 0; x < W; x++) {
      Column& k = col[x];
      const float v = first >= 0 ? (k.temp - mid) / span + 0.5f : 0.45f;
      const float wx = x + drift;
      const float rough = (noise(wx * 0.055f, seed) - 0.5f) * 9 + (noise(wx * 0.17f, seed + 9) - 0.5f) * 4.5f;
      k.ridge = mix(RIDGE_LO, RIDGE_HI, v) + rough;
      k.back = 158 + (noise(wx * 0.018f + 40, seed + 3) - 0.5f) * 46 + (noise(wx * 0.075f, seed + 5) - 0.5f) * 10;
      k.ground = GROUND + (noise(x * 0.014f, seed + 7) - 0.5f) * 16 + (noise(x * 0.06f, seed + 8) - 0.5f) * 3;
    }
    for (int x = 0; x < 64; x++) col[x].ground = mix(col[x].ground, GROUND + 2, smooth(64, 44, x));   // level yard for the cabin
  }

  // ---------------------------------------------------------------- engraving

  // Horizontal cuts, slightly wavering, thicker as the tone darkens.
  bool cut(int x, int y, float tone, float period = 4, float slope = 0, float sway = 5, float rough = 0.34f) const {
    if (tone <= 0.02f) return false;
    if (tone >= 0.985f) return true;
    const float wob = noise(x * 0.021f, y * 0.05f) * sway + slope * x;
    float s = (y + wob) / period;
    const int row = down(s);
    s -= row;
    const float d = fabsf(s - 0.5f) * 2;                      // 1 at the edge of a cut, 0 in the middle
    const float grain = (rnd(x >> 1, row) - 0.5f) * rough;
    return d + grain < tone * 1.12f - 0.06f;
  }

  // Each layer stops where the next one covers it. That halves the work, which matters on the small chip.
  void sky() {
    float high[W];                                            // high up the change from day to night is abrupt, so the lettering stays on clean ground
    int end = 0;
    for (int x = 0; x < W; x++) { high[x] = smooth(0.30f, 0.70f, col[x].night); end = std::max(end, int(col[x].back)); }
    for (int y = 0; y < end; y++) {
      const float low = 0.42f * smooth(70, 178, float(y));    // 0 high in the sky, more at the horizon
      const float blend = smooth(84, 112, float(y));
      for (int x = 0; x < W; x++) {
        const Column& k = col[x];
        if (y >= int(k.back)) continue;
        const float tone = k.night > 0.93f ? 1 : mix(high[x], k.night * (1 - low * k.glow) + 0.10f * k.glow * (1 - k.night), blend);
        if (tone < 0.03f) continue;
        if (cut(x, y, tone)) c.set(x, y, true);
      }
    }
    stars();
  }

  void stars() {
    const int64_t slot = now / 86400;
    for (int i = 0; i < 150; i++) {
      const int x = int(rnd(i, 71 + int(slot % 7)) * W), y = 4 + int(powf(rnd(i, 72), 1.2f) * 160);
      const Column& k = col[x];
      if (k.night < 0.9f || rnd(i, 73) * 100 < k.cloud) continue;
      c.set(x, y, false);
      if (i % 9 == 0) { c.set(x - 1, y, false); c.set(x + 1, y, false); c.set(x, y - 1, false); c.set(x, y + 1, false); }
      if (i % 37 == 0) { c.set(x - 2, y, false); c.set(x + 2, y, false); c.set(x, y - 2, false); c.set(x, y + 2, false); }
    }
  }

  void aurora() {
    if (w.aurora.list.empty() || !cfg.located) return;
    // Geomagnetic latitude decides how strong a storm has to be to show overhead.
    const float maglat = geomagnetic();
    for (int x = 0; x < W; x++) {
      const Column& k = col[x];
      if (k.night < 0.93f || k.cloud > 75) continue;
      float kp = 0;
      const int64_t t = timeAt(x);
      for (const Kp& q : w.aurora.list) if (t >= q.t && t < q.t + 10800) kp = q.kp;
      const float need = (67 - fabsf(maglat)) / 2.0f;
      const float s = clamp01((kp - need + 1) / 3) * (1 - k.cloud / 110);
      if (s <= 0.05f) continue;
      const float base = 146 + sinf(x * 0.035f + 1) * 11 + sinf(x * 0.09f) * 5;
      const float len = (18 + 46 * s) * (0.55f + 0.45f * noise(x * 0.12f, 5));
      const float ray = noise(x * 0.55f, 8);
      for (int y = int(base - len); y < int(base); y++) {
        const float f = (y - (base - len)) / len;             // brightest at the lower hem
        if (ray * 0.55f + rnd(x, y) * 0.45f < f * f * (0.35f + 0.5f * s)) c.set(x, y, false);
      }
    }
  }

  float geomagnetic() const {
    const double r = 0.0174532925, pl = 80.8 * r, po = -72.8 * r, a = cfg.lat * r, o = cfg.lon * r;
    return float(asin(sin(a) * sin(pl) + cos(a) * cos(pl) * cos(o - po)) / r);
  }

  void sunAndMoon() {
    if (!cfg.located) return;
    // Highest point of the sun in every stretch of daylight, of the moon in every stretch of night.
    float alts[(W + 8 - NOW_X) / 4 + 1];
    for (int x = NOW_X - 4, i = 0; x <= W + 4; x += 4, i++) alts[i] = float(sun(timeAt(float(x)), cfg.lat, cfg.lon).alt);
    for (int pass = 0; pass < 2; pass++) {
      float best = -90; int bx = -1;
      for (int x = NOW_X - 4; x <= W + 4; x += 4) {
        const float s = alts[(x - NOW_X + 4) / 4];
        const bool in = x <= W - 6 && (pass == 0 ? s > -0.8 : s < -5);
        const float a = pass == 0 ? s : in ? float(moon(timeAt(float(x)), cfg.lat, cfg.lon).alt) : -90;
        if (in && a > (pass == 0 ? -0.8 : 3) && a > best) { best = a; bx = x; }
        if (!in || x + 4 > W + 4) {
          if (bx >= 0 && col[std::min(W - 1, bx)].cloud < 86) {        // an overcast sky hides them
            const int px = std::max(18, std::min(W - 20, bx));
            // Clear of the summits, except when it really is about to rise or set.
            float top = 170;
            for (int i = -14; i <= 14; i++) { const Column& k = col[std::max(0, std::min(W - 1, px + i))]; top = std::min(top, std::min(k.ridge, k.back)); }
            const float high = 150 - 46 * smooth(4, 58, float(best));
            const int y = int(mix(top + 4, std::min(high, top - 17), smooth(-1, 6, float(best))));
            if (pass == 0) drawSun(px, y); else drawMoon(px, y, float(moonPhase(timeAt(float(bx)))));
          }
          best = -90; bx = -1;
        }
      }
    }
  }

  void drawSun(int x, int y) {
    const float veil = col[x].cloud;
    const int R = 12;
    c.disc(x, y, R + 4, false);
    if (veil < 88)
      for (int i = 0; i < 24; i++) {
        const float a = i * 6.2831853f / 24, l = (i % 2 ? 19.5f : 24) - veil * 0.05f;
        for (float r = R + 4; r < l; r += 0.5f) c.set(int(lroundf(x + cosf(a) * r)), int(lroundf(y + sinf(a) * r)), true);
      }
    for (int j = -R; j <= R; j++)
      for (int i = -R; i <= R; i++) {
        const float d = sqrtf(float(i * i + j * j));
        if (d > R + 0.3f) continue;
        c.set(x + i, y + j, d > R - 1.6f || (veil < 60 && ((j & 1) && j > 0 && i < R - j)));
      }
  }

  void drawMoon(int x, int y, float phase) {
    const int R = 10;
    const float k = cosf(phase * 6.2831853f);                 // terminator
    const bool waxing = phase < 0.5f;
    const float flip = cfg.lat < 0 ? -1.0f : 1.0f;
    c.disc(x, y, R + 3, true);
    for (int j = -R; j <= R; j++) {
      const float half = sqrtf(float(R * R - j * j));
      for (int i = -int(half); i <= int(half); i++) {
        const float u = i * flip;
        const bool lit = waxing ? u > k * half : u < -k * half;
        const bool sea = noise((i + 40) * 0.28f, (j + 40) * 0.28f) > 0.66f;
        if (lit) c.set(x + i, y + j, sea && ((i + j) & 1));
        else if (fabsf(half - fabsf(float(i))) < 1 && (j & 1)) c.set(x + i, y + j, false);
      }
    }
  }

  void clouds() {
    struct Puff { float x, y, r; };
    std::vector<Puff> ps;
    const int64_t cell = 5400;
    for (int64_t t = (timeAt(-30) / cell) * cell; xOf(t) < W + 30; t += cell) {
      const float x = xOf(t);
      const int xi = std::max(0, std::min(W - 1, int(x)));
      const float cv = col[xi].cloud, wet = col[xi].rain;
      const int id = int(t / cell);
      if (!col[xi].data || (cv < 22 && wet < 0.1f)) continue;
      if (cv < 60 && rnd(id, 5) * 60 > cv) continue;
      const float s = 0.5f + cv / 125 + std::min(0.35f, wet * 0.15f);
      const float y = 126 + (rnd(id, 6) - 0.5f) * 10;
      const int n = 3 + int(s * 2);
      for (int i = 0; i < n; i++) {
        const float f = n > 1 ? float(i) / (n - 1) - 0.5f : 0;
        ps.push_back({x + f * 34 * s, y - (0.25f - f * f) * 22 * s + rnd(id, 10 + i) * 4, (6 + 6 * (1 - 4 * f * f) + rnd(id, 20 + i) * 3) * s});
      }
    }
    if (ps.empty()) return;
    // Under a broken sky the clouds have the flat base of fair weather. The more it closes, the more the base sags and frays.
    const float drift = float(now % (86400 * 365)) / 3600.0f * PX_PER_HOUR;
    float flat = 134;
    std::vector<Puff> near;                                   // only the puffs that reach this column
    auto inside = [&](float x, float y, float grow, const Puff*& hit) {
      if (y > flat + grow) return false;
      for (const Puff& p : near) {
        const float dx = x - p.x, dy = y - p.y, r = p.r + grow;
        if (dx * dx + dy * dy <= r * r) { hit = &p; return true; }
      }
      // Fill the gap between the puffs and the flat base.
      if (y > flat - 8) for (const Puff& p : near) if (fabsf(x - p.x) < p.r + grow && y > p.y) { hit = &p; return true; }
      return false;
    };
    for (int x = 0; x < W; x++) {
      near.clear();
      for (const Puff& p : ps) if (fabsf(x - p.x) < p.r + 2) near.push_back(p);
      if (near.empty()) continue;
      const float shut = smooth(60, 95, col[x].cloud), wx = x + drift;
      flat = 134 + shut * ((noise(wx * 0.021f, 77) - 0.5f) * 26 + (noise(wx * 0.09f, 78) - 0.5f) * 7);
      const bool frayed = shut > 0.3f && noise(wx * 0.07f, 79) < 0.35f + 0.25f * shut;
      for (int y = 88; y < int(flat) + 3; y++) {
        const Puff* hit = nullptr;
        if (inside(x, y, 0, hit)) {
          const bool wet = col[x].rain > 0.1f;
          const float under = smooth(flat - 24, flat, float(y)) * (wet ? 0.85f : 0.42f);
          // Billow shading: the rim of the front-most circle.
          const float dx = x - hit->x, dy = y - hit->y, d = sqrtf(dx * dx + dy * dy) / hit->r;
          const float fold = d > 0.8f && dy > -hit->r * 0.2f ? 0.28f : 0;
          const float day = clamp01(under + fold), n = col[x].night;
          c.set(x, y, cut(x, y, mix(day, clamp01(0.95f - 0.36f * (1 - under)), smooth(0.3f, 0.75f, n)), 3, 0, 3, 0.2f));
        } else if (inside(x, y, 1.6f, hit)) {
          if (!frayed || y < flat - 2) c.set(x, y, col[x].night <= 0.5f);
        }
      }
    }
  }

  void weather(bool front) {   // rain and snow at the hours they are due
    for (int gx = -4; gx < W + 10; gx += 5)
      for (int gy = 134; gy < RULER - 4; gy += 6) {
        const int x = gx + int(rnd(gx, gy) * 5), y = gy + int(rnd(gy, gx) * 6);
        const int xi = std::max(0, std::min(W - 1, x));
        const Column& k = col[xi];
        if (!k.data || k.rain < 0.1f || y > k.ground + 8) continue;
        const float dens = clamp01(0.22f + k.rain * 0.36f);
        const bool snow = k.snow > 0.05f;
        if (front == snow || rnd(gx + 7, gy + 3) > dens) continue;   // snow falls behind the ridge, rain in front
        if (snow) flake(c, x, y, hash(gx, gy) & 3, k.night > 0.5f);
        else streak(c, x, y, k.wind, k.night > 0.5f);
      }
  }
  void ridges() {
    for (int x = 0; x < W; x++) {
      const Column& k = col[x];
      for (int y = int(k.back); y < int(k.ridge); y++) {      // distant range: one even tint
        const float tone = mix(0.20f + 0.10f * smooth(k.back, k.back + 30, y), 0.86f, k.night);
        c.set(x, y, cut(x, y, tone, 4, 0.0f, 9));
      }
      c.set(x, int(k.back), k.night <= 0.5f);
    }
    const float drift = float(now % (86400 * 365)) / 3600.0f * PX_PER_HOUR;
    for (int x = 0; x < W; x++) {
      const Column& k = col[x];
      const int l = std::max(0, x - 3), r = std::min(W - 1, x + 3);
      const float slope = (col[r].ridge - col[l].ridge) / float(r - l);   // positive: falls to the right
      const float frost = smooth(1.0f, -1.0f, k.temp);                    // white where it freezes
      for (int y = int(k.ridge); y < int(k.ground); y++) {
        const float u = y - k.ridge, wx = x + drift;
        // Spurs: ridged noise stretched down the slope.
        const float n1 = fabsf(noise(wx * 0.05f + u * 0.018f, u * 0.013f + 3) - 0.5f) * 2;
        const float n2 = noise(wx * 0.07f - u * 0.03f, u * 0.035f + 11);
        const float relief = clamp01(0.5f + slope * 0.55f + (n1 - 0.38f) * 1.1f + (n2 - 0.5f) * 0.5f);
        const float day = mix(0.26f + 0.66f * relief, 0.66f * smooth(0.46f, 1.0f, relief), frost);
        const float night = mix(0.99f - 0.30f * (1 - relief), 0.94f - 0.60f * smooth(1.0f, 0.2f, relief), frost);
        const float tone = mix(day, night, smooth(0.2f, 0.8f, k.night));
        c.set(x, y, cut(x, y - int(k.ridge * 0.6f), tone, 4, -0.42f, 7, 0.14f));
      }
      const int y = int(k.ridge);                                         // the ridge line itself
      const bool n = k.night > 0.5f;
      const int yn = x + 1 < W ? int(col[x + 1].ridge) : y;
      for (int j = std::min(y, yn); j <= std::max(y, yn); j++) {
        c.set(x, j - 2, n); c.set(x, j - 1, !n); c.set(x, j, !n); c.set(x, j + 1, n && frost < 0.5f ? true : c.get(x, j + 1));
      }
    }
  }

  // ---------------------------------------------------------------- foreground

  void foreground() {
    for (int x = 0; x < W; x++) {
      const Column& k = col[x];
      const bool white = k.depth > 0.01f || k.temp < -1;
      const bool n = k.night > 0.5f;
      for (int y = int(k.ground); y < RULER; y++) {
        const float u = y - k.ground;
        const float g = noise(x * 0.035f, y * 0.16f);
        const float day = white ? (g > 0.60f ? 0.30f : 0.0f) : 0.42f + 0.35f * g;
        const float night = white ? (g > 0.52f ? 0.78f : 0.30f) : 0.94f;
        c.set(x, y, cut(x, y, clamp01(mix(day, night, smooth(0.25f, 0.75f, k.night)) + (u < 2 ? -0.2f : 0)), 3, 0, 7, 0.24f));
      }
      const int y = int(k.ground);
      c.set(x, y - 1, n); c.set(x, y, !n);
    }
    const int seed = int(cfg.lat * 53 + cfg.lon * 17);
    for (int i = 0; i < 46; i++) {
      const float f = rnd(i, seed);
      const int x = 66 + int(f * (W - 62));
      if (noise(x * 0.022f, seed + 2) < 0.38f) continue;                  // glades
      spruce(x, 13 + int(rnd(i, seed + 1) * 21), i);
    }
    spruce(8, 34, 91); spruce(56, 24, 92);
  }

  void spruce(int x, int h, int id) {
    if (x < 0 || x >= W) return;
    const Column& k = col[x];
    const bool n = k.night > 0.5f, snow = k.depth > 0.02f || (k.snow > 0.05f);
    const int base = int(k.ground) + 3 + id % 4;
    const float lean = std::min(0.32f, std::max(0.0f, k.wind - 3) * 0.028f);
    for (int j = 0; j <= h; j++) {
      const float f = float(j) / h;                                       // 0 top, 1 bottom
      const float tier = fmodf(j, 5.2f) / 5.2f;
      const float half = (0.8f + f * h * 0.25f) * (0.52f + 0.48f * tier);
      const float cx = x + lean * (h - j);
      const int y = base - h + j;
      const int a = int(lroundf(cx - half)), b = int(lroundf(cx + half));
      c.set(a - 1, y, n); c.set(b + 1, y, n);
      for (int i = a; i <= b; i++) {
        const bool lit = snow && tier < 0.42f && i < cx + half * 0.45f && j > 2;
        c.set(i, y, n ? !(lit || (i == a && (j & 1))) : !lit);
      }
      if (n) { c.set(a, y, tier > 0.8f ? false : c.get(a, y)); }
    }
    for (int j = 1; j < 4; j++) c.set(x, base + j, !n || snow);
  }

  void cabin() {
    const int gx = NOW_X - 13, gy = int(col[NOW_X].ground) + 4;           // left wall, floor line
    const bool n = dark(this, NOW_X, 0);
    const Column& k = col[NOW_X];
    const bool snow = k.depth > 0.01f;
    const int ww = 26, wh = 13, rh = 12;
    for (int j = 0; j <= rh; j++) {                                       // roof, with a clear edge
      const int half = 2 + j * (ww / 2 + 3) / rh;
      for (int i = -half - 2; i <= half + 2; i++) c.set(NOW_X + i, gy - wh - rh + j - 1, n);
    }
    c.fill(gx - 1, gy - wh - 1, ww + 2, wh + 2, n);
    for (int j = 0; j <= rh; j++) {
      const int half = 1 + j * (ww / 2 + 3) / rh;
      for (int i = -half; i <= half; i++) {
        const bool edge = i <= -half + 1 || i >= half - 1 || j == rh;
        c.set(NOW_X + i, gy - wh - rh + j, snow ? (n ? false : edge) : (n ? (edge ? false : (j & 1)) : true));
      }
    }
    for (int j = 0; j < wh; j++)                                          // timber walls
      for (int i = 0; i < ww; i++) c.set(gx + i, gy - wh + 1 + j, n ? !(j % 4 == 3 && ((i + j) & 1)) : (j % 3 != 1) || i == 0 || i == ww - 1);
    const bool lit = n || k.glow > 0.35f;                                 // someone is home after dark
    auto window = [&](int x, int y) {
      c.fill(x - 1, y - 1, 8, 8, lit); c.fill(x, y, 6, 6, !lit);
      c.fill(x + 3, y, 1, 6, lit); c.fill(x, y + 3, 6, 1, lit);
      if (!lit) { c.fill(x - 1, y - 1, 8, 8, false); c.fill(x, y, 6, 6, true); c.fill(x + 3, y, 1, 6, false); c.fill(x, y + 3, 6, 1, false); }
    };
    window(gx + 4, gy - wh + 4); window(gx + 16, gy - wh + 4);
    // Chimney and smoke. The smoke leans with the wind; no smoke when it is warm.
    c.fill(NOW_X + 6, gy - wh - rh - 1, 5, 8, n); c.fill(NOW_X + 7, gy - wh - rh, 3, 7, !n);
    if (k.data && k.temp < 12) {
      const float push = 0.12f + std::min(1.5f, k.wind * 0.13f);
      for (int i = 0; i < 26; i++) {
        const float x = NOW_X + 8.5f + i * push + sinf(i * 0.42f) * 1.6f, r = 0.9f + i * 0.075f;
        c.disc(x, gy - wh - rh - 3 - i, r + 1, n);
      }
      for (int i = 0; i < 26; i++) {
        const float x = NOW_X + 8.5f + i * push + sinf(i * 0.42f) * 1.6f, r = 0.9f + i * 0.075f;
        const float cy = gy - wh - rh - 3 - i;
        for (int v = -3; v <= 3; v++) for (int u = -3; u <= 3; u++)
          if (u * u + v * v <= r * r && (i < 9 || rnd(i * 7 + u, v) > (i - 9) * 0.045f)) c.set(int(x) + u, int(cy) + v, !n);
      }
    }
  }

  // The track runs past the cabin. The train is as many minutes away as it is far down the line.
  void railway() {
    if (cfg.stopA.empty()) return;
    const int y = RULER - 6;
    for (int x = 0; x < W; x++) {
      const bool n = dark(this, x, y);
      c.set(x, y - 1, n); c.set(x, y, !n); c.set(x, y + 1, n); c.set(x, y + 2, x % 5 < 3 ? !n : n); c.set(x, y + 3, n);
    }
    const Trip* t = nextTrip();
    if (!t) return;
    const float mins = float(t->expected - now) / 60;
    if (mins > 40 || mins < -1) return;
    train(NOW_X + 24 + int(std::max(0.0f, mins) * 8), y - 1);
  }
  const Trip* nextTrip() const {
    if (now - w.trips.fetched > 1800) return nullptr;
    for (const Trip& t : w.trips.list) if (!t.cancelled && !t.bus && t.expected >= now - 60) return &t;
    return nullptr;
  }
  void train(int x, int y) {
    for (int car = 0; car < 3; car++) {
      const int cx = x + car * 31;
      if (cx > W) break;
      const bool n = dark(this, cx, y);
      for (int j = 0; j < 12; j++) {
        const int nose = car == 0 ? (j < 7 ? 6 - j : 0) : 0;              // sloped front
        for (int i = nose - 2; i < 31; i++) { c.set(cx + i, y - 11 + j, n); if (!j) c.set(cx + i, y - 12, n); }
        for (int i = nose; i < 29; i++) {
          const bool win = j >= 3 && j <= 6 && i > 7 && (i % 5) < 3;
          const bool band = j == 9;
          c.set(cx + i, y - 11 + j, n ? (win ? false : !(j == 0 || band || i == nose)) : !(win || band));
        }
      }
      for (int i = 4; i < 28; i += 7) c.fill(cx + i, y, 3, 1, !n);
    }
  }

  // ---------------------------------------------------------------- lettering

  void ruler() {
    c.fill(0, RULER, W, H - RULER, false);
    c.fill(0, RULER, W, 1, true);
    // The cheapest hours of power are the heavy part of the ruler.
    if (const float limit = cheapLimit(); limit > -1e8f)
      for (int x = NOW_X; x < W; x++) {
        const int64_t t = timeAt(x);
        for (const Price& p : w.prices.hours) if (t >= p.t && t < p.t + 3600 && p.v <= limit) { c.fill(x, RULER, 1, 4, true); break; }
      }
    const int64_t mid = localMidnight(cfg.tz, now);
    for (int h = 0; h <= 54; h++) {
      const int64_t t = mid + h * 3600;
      const float x = xOf(t);
      if (x < NOW_X + 8 || x > W - 8) continue;
      const Civil l = local(cfg.tz, t);
      if (l.hour % 6 == 3) c.fill(int(x), RULER, 1, 5, true);
    }
    c.fill(NOW_X - 1, RULER - 1, 3, 7, true);
    for (int j = 0; j < 4; j++) c.fill(NOW_X - 3 + j, RULER + 1 + j, 7 - 2 * j, 1, true);
  }
  float cheapLimit() const {   // the four cheapest of the coming 24 hours, if they are worth moving a load for
    std::vector<float> v;
    for (const Price& p : w.prices.hours) if (p.t > now - 3600 && p.t < now + 86400) v.push_back(p.v);
    if (v.size() < 8) return -1e9f;
    std::sort(v.begin(), v.end());
    float sum = 0;
    for (float q : v) sum += q;
    const float mean = sum / v.size();
    return v[3] < mean * 0.85f ? v[3] : -1e9f;
  }

  void hourLabels() {
    const int64_t mid = localMidnight(cfg.tz, now);
    for (int h = 0; h <= 54; h++) {
      const int64_t t = mid + h * 3600;
      const float x = xOf(t);
      if (x < NOW_X + 14 || x > W - 10) continue;
      const Civil l = local(cfg.tz, t);
      if (l.hour % 6) continue;
      char b[8];
      snprintf(b, sizeof b, "%02d", cfg.clock12 ? (l.hour % 12 ? l.hour % 12 : 12) : l.hour);
      c.text(font_small, int(x), RULER + 11, b, true, Align::Center, 1);
    }
  }

  void spotHeights() {   // highest and lowest temperature, marked like summits on a map
    if (xmax < 0) return;
    auto mark = [&](int x, float t) {
      const int y = int(col[x].ridge) - 6;
      int px = std::max(16, std::min(W - 18, x));
      for (int i = 0; i < 16 && dark(this, px - 13, y) != dark(this, px + 13, y); i++) px += px > W / 2 ? -1 : 1;   // not across dusk or dawn
      c.textOn(font_text, px, y, tempText(cfg, t), dark, this, Align::Center, 2);
    };
    if (tmax - tmin >= 1.5f && abs(xmax - xmin) > 34) mark(xmin, tmin);
    mark(xmax, tmax);
  }

  void lettering() {
    const std::string time = clockText(cfg, now);
    c.textOn(font_clock, 8, 77, time, dark, this, Align::Left, 3);
    c.textOn(font_text, 12, 97, dateText(cfg, now), dark, this, Align::Left, 2);
    if (w.weather.fetched && now - w.weather.fetched < 6 * 3600) {
      c.textOn(font_large, W - 10, 43, tempText(cfg, w.weather.temp), dark, this, Align::Right, 3);
      c.textOn(font_text, W - 12, 63, conditionText(cfg.lang, w.weather.code), dark, this, Align::Right, 2);
      if (w.indoor.ok) {
        const std::string in = (cfg.lang == Lang::Nb ? "Inne " : "Inside ") + tempText(cfg, w.indoor.temp);
        c.textOn(font_small, W - 12, 80, in, dark, this, Align::Right, 2);
      }
    }
  }

  void strip(const std::vector<Signal>& s) {
    if (s.empty() || s[0].priority < QUIET_BELOW) {
      c.text(font_text, W / 2, 285, Canvas::fit(font_text, almanac(cfg, now), W - 20), true, Align::Center);
      return;
    }
    const std::string second = !s[0].detail.empty() ? s[0].detail : s.size() > 1 && s[1].priority >= QUIET_BELOW ? s[1].text : almanac(cfg, now);
    c.text(font_title, 10, 278, Canvas::fit(font_title, s[0].text, W - 20));
    c.text(font_text, 10, 296, Canvas::fit(font_text, second, W - 20));
  }
};

}  // namespace

void drawScene(Canvas& c, const World& w, const Config& cfg, int64_t now, const std::vector<Signal>& signals, Backdrop* back) {
  c.clear();
  const std::unique_ptr<Scene> scene(new Scene(c, w, cfg, now));   // too large for a task stack
  Scene& s = *scene;
  s.sky();
  s.aurora();
  s.sunAndMoon();
  s.clouds();
  s.weather(false);
  s.ridges();
  s.weather(true);
  s.foreground();
  s.cabin();
  s.railway();
  s.spotHeights();
  s.ruler();
  s.hourLabels();
  s.lettering();
  s.strip(signals);
  if (back) for (int x = 0; x < W; x++) back->dark[x] = s.col[x].night > 0.5f;
}

Motion motionNow(const World& w, const Config& cfg, int64_t now) {
  if (!cfg.motion) return Motion::None;
  for (const Hour& h : w.weather.hours)
    if (now >= h.t && now < h.t + 3600 && h.rain >= 0.1f) return h.snow > 0.05f ? Motion::Snow : Motion::Rain;
  return Motion::None;
}

void drawMotion(Canvas& c, const Backdrop& back, float wind, Motion m, int frame) {
  if (m == Motion::None) return;
  for (int i = 0; i < 26; i++) {
    const float speed = m == Motion::Snow ? 3.0f + rnd(i, 1) * 2 : 13.0f + rnd(i, 1) * 5;
    const int top = 134, span = RULER - 8 - top;
    const float d = fmodf(rnd(i, 2) * span + frame * speed, float(span));
    const int y = top + int(d);
    int x = int(rnd(i, 3) * 84 + d * std::min(0.8f, wind * 0.05f));
    if (m == Motion::Snow) x += int(sinf(frame * 0.35f + i) * 2.5f);
    x = (x + 92) % 92;
    if (m == Motion::Snow) flake(c, x, y, i & 3, back.dark[x]); else streak(c, x, y, wind, back.dark[x]);
  }
}

}  // namespace utsyn
