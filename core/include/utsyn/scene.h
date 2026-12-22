// The picture: the next 24 hours as a woodcut, and the pages around it.
#pragma once
#include "utsyn/canvas.h"
#include "utsyn/clock.h"
#include "utsyn/model.h"
#include "utsyn/signals.h"

namespace utsyn {

// Horizontal time axis: the cabin at NOW_X is now, the right edge about 24 hours ahead.
constexpr int NOW_X = 30;
constexpr float PX_PER_HOUR = (W - NOW_X) / 24.0f;

enum class Motion { None, Rain, Snow };
struct Backdrop { bool dark[W]; };   // which columns of the last scene are night

// Draws the whole landscape. Deterministic: same world, config and time give the same pixels.
void drawScene(Canvas& c, const World& w, const Config& cfg, int64_t now, const std::vector<Signal>& signals, Backdrop* back = nullptr);
// What moves right now, if anything. Movement always means "this is happening".
Motion motionNow(const World& w, const Config& cfg, int64_t now);
// Draws falling rain or snow for animation frame `frame` on top of a finished scene.
void drawMotion(Canvas& c, const Backdrop& back, float wind, Motion m, int frame);

void drawNumbers(Canvas& c, const World& w, const Config& cfg, int64_t now);
void drawSetup(Canvas& c, Lang lang, const std::string& ssid, const std::string& pass, const std::string& url);
void drawSettings(Canvas& c, Lang lang, const std::string& url, const std::string& pin);
void drawMessage(Canvas& c, const std::string& title, const std::string& line);

}  // namespace utsyn
