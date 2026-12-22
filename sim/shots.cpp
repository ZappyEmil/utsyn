// Renders every scenario to PBM files: shots <outdir> [en|nb]
#include <cstdio>
#include <string>
#include "scenarios.h"
using namespace utsyn;
static void save(const Canvas& c, const std::string& path) {
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) { perror(path.c_str()); exit(1); }
  fprintf(f, "P4\n%d %d\n", W, H);
  fwrite(c.buf, 1, sizeof c.buf, f);
  fclose(f);
}
int main(int argc, char** argv) {
  const std::string dir = argc > 1 ? argv[1] : ".";
  const Lang lang = argc > 2 && std::string(argv[2]) == "nb" ? Lang::Nb : Lang::En;
  static Canvas c;
  for (const Recipe& r : RECIPES) {
    const Scenario s = cook(r, lang);
    drawScene(c, s.w, s.cfg, s.now, findSignals(s.w, s.cfg, s.now));
    save(c, dir + "/" + r.name + ".pbm");
  }
  const Scenario s = cook(RECIPES[1], lang);
  drawNumbers(c, s.w, s.cfg, s.now); save(c, dir + "/numbers.pbm");
  const Scenario q = cook(RECIPES[4], lang);
  drawNumbers(c, q.w, q.cfg, q.now); save(c, dir + "/numbers-plain.pbm");
  drawSetup(c, lang, "Utsyn-832C", "fjord-4821", "192.168.4.1"); save(c, dir + "/setup.pbm");
  drawSettings(c, lang, "http://192.168.1.50", "481920"); save(c, dir + "/settings.pbm");
}
