// Utsyn: the next 24 hours as a woodcut, and the one thing worth knowing.
#include <sys/time.h>
#include <time.h>

#include <algorithm>
#include <memory>

#include "app.h"
#include "board.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_pm.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "panel.h"
#include "scenarios.h"
#include "utsyn/parse.h"
#include "utsyn/scene.h"

using namespace utsyn;
static const char* TAG = "utsyn";
App app;

int64_t upMs() { return esp_timer_get_time() / 1000; }
int64_t nowSec() { const time_t t = time(nullptr); return t > 1790000000 ? int64_t(t) : 0; }
const char* version() { return esp_app_get_description()->version; }

// ---------------------------------------------------------------- storage

static nvs_handle_t store;
static std::string load(const char* k) {
  size_t n = 0;
  if (nvs_get_str(store, k, nullptr, &n) != ESP_OK || !n) return "";
  std::string s(n, 0);
  nvs_get_str(store, k, &s[0], &n);
  s.resize(n - 1);
  return s;
}
void storeConfig() {
  if (nvs_set_str(store, "config", saveConfig(app.cfg).c_str()) != ESP_OK || nvs_commit(store) != ESP_OK) ESP_LOGE(TAG, "could not save the settings");
}
static void storageInit() {
  esp_err_t e = nvs_flash_init();
  if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) { ESP_ERROR_CHECK(nvs_flash_erase()); e = nvs_flash_init(); }
  ESP_ERROR_CHECK(e);
  ESP_ERROR_CHECK(nvs_open("utsyn", NVS_READWRITE, &store));
  loadConfig(load("config"), app.cfg);
  app.token = load("token");
  if (app.token.empty()) {
    char b[33];
    for (int i = 0; i < 4; i++) snprintf(b + i * 8, 9, "%08lx", (unsigned long)esp_random());
    app.token = b;
    nvs_set_str(store, "token", b); nvs_commit(store);
  }
}

// ---------------------------------------------------------------- settings mode

bool settingsOpen() { std::lock_guard<std::mutex> l(app.lock); return upMs() < app.settingsUntil; }
void openSettings() {
  char b[8];
  snprintf(b, sizeof b, "%06lu", (unsigned long)(esp_random() % 1000000));
  std::lock_guard<std::mutex> l(app.lock);
  app.pin = b; app.pinMisses = 0; app.settingsUntil = upMs() + 600000;
  app.page = Page::Settings;
}
static void closeSettings() {
  { std::lock_guard<std::mutex> l(app.lock); app.settingsUntil = 0; }
  app.page = Page::Scene;
}

// ---------------------------------------------------------------- drawing

static Canvas canvas, base;
static Backdrop backdrop;
static Motion motion = Motion::None;
static float motionWind = 0;
static std::vector<std::string> dismissed;
static std::string headline;                                     // id of the signal on the strip

static void present(const Canvas& c) {
  panelShow(c);
  std::lock_guard<std::mutex> l(app.lock);
  app.shown = c;
}

static void render() {
  World w; Config cfg;
  std::string ip, pin, ap, pass, trouble;
  int64_t now = nowSec();
  { std::lock_guard<std::mutex> l(app.lock); w = app.world; cfg = app.cfg; ip = app.ip; pin = app.pin; ap = app.apName; pass = app.apPass; trouble = app.joinError; }
  motion = Motion::None;
  headline.clear();
  const bool nb = cfg.lang == Lang::Nb;
  const int demo = app.demo;
  if (demo >= 0) {
    const Scenario s = cook(RECIPES[demo % RECIPE_COUNT], cfg.lang);
    w = s.w; cfg = s.cfg; now = s.now;
  } else if (app.link == Link::Setup) { drawSetup(canvas, cfg.lang, ap, pass, "192.168.4.1"); present(canvas); return; }

  if (app.page == Page::Settings && settingsOpen()) {
    if (ip.empty()) drawMessage(canvas, nb ? "Ikke p\u00e5 nett" : "Not online", nb ? "Hold KEY i 8 sekunder for \u00e5 sette opp Wi-Fi p\u00e5 nytt." : "Hold KEY for 8 seconds to set up Wi-Fi again.");
    else drawSettings(canvas, cfg.lang, "http://" + ip, pin);
  } else if (!now) {
    drawMessage(canvas, "Utsyn", app.link == Link::Failed ? (nb ? "F\u00e5r ikke kontakt med Wi-Fi. Pr\u00f8ver igjen. Hold KEY i 8 sekunder for \u00e5 velge et annet nett." : "Cannot reach the Wi-Fi. Still trying. Hold KEY for 8 seconds to choose another.")
                                                          : (nb ? "Stiller klokka \u2026" : "Setting the clock \u2026"));
  } else if (demo < 0 && !cfg.located && trouble == "place") {
    drawMessage(canvas, nb ? "Fant ikke stedet" : "Place not found", ((nb ? "Ingen steder heter \u00ab" : "Nothing is called \u201c") + cfg.place + (nb ? "\u00bb. Hold KEY i to sekunder og pr\u00f8v en annen skrivem\u00e5te." : "\u201d. Hold KEY for two seconds and try another spelling.")).c_str());
  } else if (app.page == Page::Numbers) drawNumbers(canvas, w, cfg, now);
  else {
    auto signals = findSignals(w, cfg, now);
    // Forget dismissals once the thing itself is gone.
    if (demo < 0) dismissed.erase(std::remove_if(dismissed.begin(), dismissed.end(), [&](const std::string& d) {
      return std::none_of(signals.begin(), signals.end(), [&](const Signal& s) { return s.id == d; }); }), dismissed.end());
    signals.erase(std::remove_if(signals.begin(), signals.end(), [&](const Signal& s) { return std::find(dismissed.begin(), dismissed.end(), s.id) != dismissed.end(); }), signals.end());
    if (!signals.empty() && signals[0].priority >= QUIET_BELOW) headline = signals[0].id;
    drawScene(canvas, w, cfg, now, signals, &backdrop);
    if (!cfg.saver) motion = motionNow(w, cfg, now);
    motionWind = w.weather.wind;
    base = canvas;
  }
  present(canvas);
}

// ---------------------------------------------------------------- buttons

enum Press { Nothing, Key, Boot, HoldKey, LongKey };
static Press buttons() {
  static int64_t down = 0, bootAt = 0;
  static int stage = 0;
  const int fake = app.press.exchange(0);
  if (fake) return fake == 1 ? Key : fake == 2 ? Boot : HoldKey;
  const int64_t t = upMs();
  Press r = Nothing;
  if (keyDown()) {
    if (!down) { down = t; stage = 0; }
    if (stage == 0 && t - down > 1500) { stage = 1; r = HoldKey; }
    if (stage == 1 && t - down > 8000) { stage = 2; r = LongKey; }
  } else if (down) {
    if (stage == 0 && t - down > 30) r = Key;
    down = 0;
  }
  if (bootDown()) { if (!bootAt) bootAt = t; }
  else if (bootAt) { if (t - bootAt > 30 && r == Nothing) r = Boot; bootAt = 0; }
  return r;
}

static void power(bool saver) {
  esp_pm_config_t c = {};
  c.max_freq_mhz = 240; c.min_freq_mhz = saver ? 40 : 80; c.light_sleep_enable = saver;
  if (const esp_err_t e = esp_pm_configure(&c)) ESP_LOGW(TAG, "power management: %s", esp_err_to_name(e));
}

extern "C" void app_main() {
  panelInit();
  boardInit();
  storageInit();
  consoleStart();
  if (const int64_t t = rtcRead(); t > 1790000000) { const timeval tv = {time_t(t), 0}; settimeofday(&tv, nullptr); }
  app.world.battery = batteryPercent();
  bool saver = app.cfg.saver;
  power(saver);
  netStart();
  webStart();
  ESP_LOGI(TAG, "version %s", version());

  int64_t minute = -1, pageUntil = 0, frameAt = 0, roomAt = 0;
  int frame = 0;
  bool confirmed = false;
  for (;;) {
    const int64_t up = upMs();
    switch (buttons()) {
      case Key:
        if (app.page == Page::Settings) closeSettings();
        else app.page = app.page == Page::Scene ? Page::Numbers : Page::Scene;
        pageUntil = up + 60000; app.dirty = true;
        break;
      case Boot:
        if (app.page != Page::Scene) { if (app.page == Page::Settings) closeSettings(); app.page = Page::Scene; }
        else if (!headline.empty()) { dismissed.push_back(headline); if (dismissed.size() > 16) dismissed.erase(dismissed.begin()); }
        app.dirty = true;
        break;
      case HoldKey:
        if (app.link != Link::Setup) { openSettings(); app.dirty = true; }
        break;
      case LongKey:
        drawMessage(canvas, "Wi-Fi", app.cfg.lang == Lang::Nb ? "Starter oppsettet p\u00e5 nytt \u2026" : "Starting setup again \u2026"); present(canvas);
        netForget();
        break;
      default: break;
    }
    if (app.page == Page::Numbers && up > pageUntil) { app.page = Page::Scene; app.dirty = true; }
    if (app.page == Page::Settings && !settingsOpen()) { app.page = Page::Scene; app.dirty = true; }

    if (up >= roomAt) {
      roomAt = up + 60000;
      float t, h;
      const bool ok = readRoom(t, h);
      const int b = batteryPercent();
      std::lock_guard<std::mutex> l(app.lock);
      Indoor& in = app.world.indoor;
      if (ok) in = {true, t + app.cfg.tempOffset, h}; else in.ok = false;
      app.world.battery = b;
      if (app.cfg.saver != saver) { saver = app.cfg.saver; power(saver); }
    }

    const int64_t now = nowSec();
    if (app.dirty.exchange(false) || now / 60 != minute) {
      minute = now / 60;
      const int64_t t0 = upMs();
      render();
      app.drawMs = int(upMs() - t0);
      frameAt = upMs() + 400;
    } else if (motion != Motion::None && up >= frameAt) {
      frameAt = up + 280;
      canvas = base;
      drawMotion(canvas, backdrop, motionWind, motion, frame++);
      present(canvas);
    }
    // A new version has proved itself once it has drawn for half a minute. Otherwise the old one returns at the next restart.
    if (!confirmed && up > 30000) { confirmed = true; esp_ota_mark_app_valid_cancel_rollback(); }
    vTaskDelay(pdMS_TO_TICKS(40));
  }
}
