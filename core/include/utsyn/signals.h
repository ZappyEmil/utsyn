// Decides what deserves attention right now. Pure functions, no I/O.
#pragma once
#include "utsyn/model.h"

namespace utsyn {

struct Signal {
  std::string id;       // stable while it is about the same thing, so it can be dismissed
  std::string text;     // one line, the whole point
  std::string detail;   // optional second line
  int priority = 0;     // 0..100
};

// Below this the display stays quiet and shows the almanac line instead.
constexpr int QUIET_BELOW = 20;

std::vector<Signal> findSignals(const World& w, const Config& cfg, int64_t now);   // sorted, strongest first
std::string almanac(const Config& cfg, int64_t now);                               // the quiet line
bool commuteWindow(const Config& cfg, int64_t now, bool& homeward);

std::string clockText(const Config& cfg, int64_t t);
std::string dateText(const Config& cfg, int64_t t);
std::string tempText(const Config& cfg, float c);
std::string conditionText(Lang l, int wmo);

}  // namespace utsyn
