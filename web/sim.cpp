// Browser simulator: the firmware's own drawing code, compiled to WebAssembly.
#include "scenarios.h"
using namespace utsyn;
static Canvas canvas;
static std::string line;
extern "C" {
int utsyn_count() { return RECIPE_COUNT; }
const char* utsyn_name(int i) { return RECIPES[i].name; }
const uint8_t* utsyn_buffer() { return canvas.buf; }
const char* utsyn_signal() { return line.c_str(); }
// page: 0 landscape, 1 numbers. `minutes` moves the clock from the start of the scene.
void utsyn_render(int scene, int minutes, int lang, int page, int frame) {
  Recipe r = RECIPES[scene];
  int64_t t = daysFromCivil(r.y, r.mo, r.d) * 1440 + r.h * 60 + r.mi + minutes;
  const Civil c = local("UTC0", t * 60);
  r.y = c.year; r.mo = c.month; r.d = c.day; r.h = c.hour; r.mi = c.minute;
  r.wetFrom -= minutes / 60.0f; r.wetTo -= minutes / 60.0f;
  const Scenario s = cook(r, lang ? Lang::Nb : Lang::En);
  const auto sig = findSignals(s.w, s.cfg, s.now);
  line = sig.empty() || sig[0].priority < QUIET_BELOW ? almanac(s.cfg, s.now) : sig[0].text + ". " + sig[0].detail;
  if (page) { drawNumbers(canvas, s.w, s.cfg, s.now); return; }
  static Backdrop back;
  drawScene(canvas, s.w, s.cfg, s.now, sig, &back);
  drawMotion(canvas, back, s.w.weather.wind, motionNow(s.w, s.cfg, s.now), frame);
}
}
