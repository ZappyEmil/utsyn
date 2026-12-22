// 400x300 one-bit canvas. 1 = ink (black), 0 = paper.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>

namespace utsyn {

constexpr int W = 400, H = 300;

struct Glyph { uint16_t cp; uint32_t off; uint8_t w, h; int8_t x, y; uint8_t adv; };
struct Font { const Glyph* glyphs; int count; const uint8_t* bits; int px; };
extern const Font font_clock, font_large, font_title, font_text, font_small;

enum class Align { Left, Center, Right };

class Canvas {
 public:
  uint8_t buf[W * H / 8];
  Canvas() { clear(); }
  void clear(bool ink = false) { memset(buf, ink ? 0xFF : 0, sizeof buf); }
  void set(int x, int y, bool ink) {
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    uint8_t& b = buf[(y * W + x) >> 3];
    const uint8_t m = 0x80 >> ((y * W + x) & 7);
    b = ink ? (b | m) : (b & ~m);
  }
  bool get(int x, int y) const {
    if (x < 0 || y < 0 || x >= W || y >= H) return false;
    return buf[(y * W + x) >> 3] & (0x80 >> ((y * W + x) & 7));
  }
  void fill(int x, int y, int w, int h, bool ink);
  void line(int x0, int y0, int x1, int y1, bool ink, int thick = 1);
  void disc(float cx, float cy, float r, bool ink);

  // Text. `ink` is the glyph colour; `halo` > 0 clears a border of the opposite colour first.
  int text(const Font& f, int x, int baseline, const std::string& s, bool ink = true,
           Align a = Align::Left, int halo = 0);
  // Per-pixel ink: `dark(ctx, x, y)` says whether the ground there is dark.
  int textOn(const Font& f, int x, int baseline, const std::string& s,
             bool (*dark)(const void*, int, int), const void* ctx, Align a, int halo);
  static int width(const Font& f, const std::string& s);
  // Shortens with an ellipsis so the text fits in `max` pixels.
  static std::string fit(const Font& f, const std::string& s, int max);
  // Greedy word wrap into at most two lines.
  static void wrap2(const Font& f, const std::string& s, int max, std::string& a, std::string& b);
};

}  // namespace utsyn
