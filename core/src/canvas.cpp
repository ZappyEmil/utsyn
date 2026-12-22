#include "utsyn/canvas.h"

#include <cmath>
#include <cstdlib>

namespace utsyn {

namespace {
uint32_t next(const char*& p) {
  const uint8_t c = *p++;
  if (c < 0x80) return c;
  int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
  if (!n) return '?';
  uint32_t v = c & (0x3F >> n);
  while (n--) {
    if ((*p & 0xC0) != 0x80) return '?';
    v = v << 6 | (*p++ & 0x3F);
  }
  return v;
}
const Glyph* find(const Font& f, uint32_t cp) {
  int lo = 0, hi = f.count - 1;
  while (lo <= hi) {
    const int m = (lo + hi) / 2;
    if (f.glyphs[m].cp == cp) return &f.glyphs[m];
    if (f.glyphs[m].cp < cp) lo = m + 1; else hi = m - 1;
  }
  return cp == '?' ? nullptr : find(f, '?');
}
bool bit(const Font& f, const Glyph& g, int i) { return f.bits[g.off + (i >> 3)] & (0x80 >> (i & 7)); }
}  // namespace

void Canvas::fill(int x, int y, int w, int h, bool ink) {
  for (int j = y; j < y + h; j++)
    for (int i = x; i < x + w; i++) set(i, j, ink);
}

void Canvas::line(int x0, int y0, int x1, int y1, bool ink, int thick) {
  const int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
  for (int e = dx + dy;;) {
    if (thick <= 1) set(x0, y0, ink);
    else fill(x0 - (thick - 1) / 2, y0 - (thick - 1) / 2, thick, thick, ink);
    if (x0 == x1 && y0 == y1) break;
    const int e2 = 2 * e;
    if (e2 >= dy) { e += dy; x0 += sx; }
    if (e2 <= dx) { e += dx; y0 += sy; }
  }
}

void Canvas::disc(float cx, float cy, float r, bool ink) {
  for (int y = (int)floorf(cy - r); y <= cy + r; y++)
    for (int x = (int)floorf(cx - r); x <= cx + r; x++)
      if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r) set(x, y, ink);
}

int Canvas::width(const Font& f, const std::string& s) {
  int w = 0;
  for (const char* p = s.c_str(); *p;)
    if (const Glyph* g = find(f, next(p))) w += g->adv;
  return w;
}

std::string Canvas::fit(const Font& f, const std::string& s, int max) {
  if (width(f, s) <= max) return s;
  std::string t = s;
  while (!t.empty()) {
    do t.pop_back(); while (!t.empty() && (t.back() & 0xC0) == 0x80);
    // Drop a lead byte that lost its continuation bytes.
    if (!t.empty() && (uint8_t)t.back() >= 0xC0) t.pop_back();
    while (!t.empty() && (t.back() == ' ' || t.back() == ',')) t.pop_back();
    if (width(f, t + "\u2026") <= max) return t + "\u2026";
  }
  return "";
}

void Canvas::wrap2(const Font& f, const std::string& s, int max, std::string& a, std::string& b) {
  a = s; b.clear();
  if (width(f, s) <= max) return;
  size_t best = 0;
  for (size_t i = s.find(' '); i != std::string::npos; i = s.find(' ', i + 1)) {
    if (width(f, s.substr(0, i)) > max) break;
    best = i;
  }
  if (!best) { a = fit(f, s, max); return; }
  a = s.substr(0, best);
  b = fit(f, s.substr(best + 1), max);
}

int Canvas::textOn(const Font& f, int x, int base, const std::string& s,
                   bool (*dark)(const void*, int, int), const void* ctx, Align al, int halo) {
  const int total = width(f, s);
  if (al == Align::Center) x -= total / 2;
  if (al == Align::Right) x -= total;
  // Large lettering changes colour exactly where the ground does; small letters change one at a time.
  const bool whole = f.px < 30;
  for (int pass = halo > 0 ? 0 : 1; pass < 2; pass++) {
    int cx = x;
    for (const char* p = s.c_str(); *p;) {
      const Glyph* g = find(f, next(p));
      if (!g) continue;
      const bool here = dark(ctx, cx + g->adv / 2, base - f.px / 3);
      for (int j = 0, i = 0; j < g->h; j++)
        for (int k = 0; k < g->w; k++, i++) {
          if (!bit(f, *g, i)) continue;
          const int px = cx + g->x + k, py = base + g->y + j;
          if (pass) { set(px, py, whole ? !here : !dark(ctx, px, py)); continue; }
          // Only the outline can reach beyond the letter.
          if (j && k && j < g->h - 1 && k < g->w - 1 && bit(f, *g, i - 1) && bit(f, *g, i + 1) && bit(f, *g, i - g->w) && bit(f, *g, i + g->w)) continue;
          for (int v = -halo; v <= halo; v++)
            for (int u = -halo; u <= halo; u++)
              if (u * u + v * v <= halo * halo + 1) set(px + u, py + v, whole ? here : dark(ctx, px + u, py + v));
        }
      cx += g->adv;
    }
  }
  return total;
}

int Canvas::text(const Font& f, int x, int base, const std::string& s, bool ink, Align a, int halo) {
  auto light = [](const void*, int, int) { return false; };
  auto dark = [](const void*, int, int) { return true; };
  return ink ? textOn(f, x, base, s, light, nullptr, a, halo) : textOn(f, x, base, s, dark, nullptr, a, halo);
}

}  // namespace utsyn
