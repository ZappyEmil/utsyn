// Wi-Fi, the setup access point, and fetching from the public sources.
#include <cmath>
#include <algorithm>
#include <cstring>

#include "app.h"
#include "board.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#include "sdkconfig.h"
#include "utsyn/clock.h"
#include "utsyn/parse.h"
#include "utsyn/signals.h"

using namespace utsyn;
static const char* TAG = "net";
static esp_netif_t* sta;
static std::atomic<bool> radioOn{false}, apOn{false};
static std::atomic<int64_t> reconnectAt{0};
static std::atomic<int> attempts{0};

// ---------------------------------------------------------------- http

static std::string agent() {
  std::string a = std::string("utsyn/") + version() + " (ESP32-S3-RLCD-4.2)";
  if (strlen(CONFIG_UTSYN_CONTACT)) a += std::string(" ") + CONFIG_UTSYN_CONTACT;
  return a;
}

static bool fetch(const std::string& url, std::string& out, const std::string& post = "", size_t limit = 400000) {
  esp_http_client_config_t c = {};
  c.url = url.c_str(); c.timeout_ms = 12000; c.crt_bundle_attach = esp_crt_bundle_attach; c.buffer_size = 2048; c.buffer_size_tx = 1024;
  esp_http_client_handle_t h = esp_http_client_init(&c);
  if (!h) return false;
  const std::string ua = agent();
  esp_http_client_set_header(h, "User-Agent", ua.c_str());
  esp_http_client_set_header(h, "ET-Client-Name", "utsyn-display");
  if (!post.empty()) { esp_http_client_set_method(h, HTTP_METHOD_POST); esp_http_client_set_header(h, "Content-Type", "application/json"); }
  bool ok = false;
  out.clear();
  if (esp_http_client_open(h, int(post.size())) == ESP_OK && (post.empty() || esp_http_client_write(h, post.data(), int(post.size())) == int(post.size()))) {
    esp_http_client_fetch_headers(h);
    const int status = esp_http_client_get_status_code(h);
    char buf[1024];
    int n;
    while ((n = esp_http_client_read(h, buf, sizeof buf)) > 0 && out.size() < limit) out.append(buf, n);
    ok = status == 200 && n == 0 && esp_http_client_is_complete_data_received(h);
    if (!ok) ESP_LOGW(TAG, "%.40s: status %d, %u bytes", url.c_str(), status, unsigned(out.size()));
  } else ESP_LOGW(TAG, "%.40s: no connection", url.c_str());
  esp_http_client_cleanup(h);
  return ok;
}

// Does anything answer? For https only the connection is tested, since home servers rarely have valid certificates.
static bool alive(const std::string& url) {
  if (url.compare(0, 8, "https://")) {
    esp_http_client_config_t c = {};
    c.url = url.c_str(); c.timeout_ms = 4000; c.disable_auto_redirect = true;
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return false;
    int st = 0;
    if (esp_http_client_open(h, 0) == ESP_OK) { esp_http_client_fetch_headers(h); st = esp_http_client_get_status_code(h); }
    esp_http_client_cleanup(h);
    return st > 0 && st != 500 && st != 502 && st != 503 && st != 504;
  }
  std::string host = url.substr(8, url.find('/', 8) - 8), port = "443";
  if (const size_t k = host.rfind(':'); k != std::string::npos) { port = host.substr(k + 1); host.resize(k); }
  addrinfo hint = {}, *r = nullptr;
  hint.ai_socktype = SOCK_STREAM;
  if (getaddrinfo(host.c_str(), port.c_str(), &hint, &r) || !r) return false;
  const int s = socket(r->ai_family, SOCK_STREAM, 0);
  bool ok = false;
  if (s >= 0) {
    fcntl(s, F_SETFL, O_NONBLOCK);
    if (!connect(s, r->ai_addr, r->ai_addrlen)) ok = true;
    else if (errno == EINPROGRESS) {
      fd_set f; FD_ZERO(&f); FD_SET(s, &f);
      timeval tv = {4, 0};
      int e = 1; socklen_t l = sizeof e;
      ok = select(s + 1, nullptr, &f, nullptr, &tv) > 0 && !getsockopt(s, SOL_SOCKET, SO_ERROR, &e, &l) && !e;
    }
    close(s);
  }
  freeaddrinfo(r);
  return ok;
}

// ---------------------------------------------------------------- jobs

static Config config() { std::lock_guard<std::mutex> l(app.lock); return app.cfg; }

// Each job returns the seconds until it wants to run again, or -1 if it failed.
static int jobPlaces(int64_t) {
  Config c = config();
  bool changed = false, failed = false;
  std::string body;
  if (!c.located && !c.place.empty()) {
    if (fetch(placeUrl(c), body)) {
      if (parsePlace(body, c)) changed = true;
      else { std::lock_guard<std::mutex> l(app.lock); app.joinError = "place"; app.dirty = true; return 3600; }
    } else failed = true;
  }
  auto stop = [&](std::string& id, std::string& name) {
    if (name.empty()) { if (!id.empty()) { id.clear(); changed = true; } return; }
    if (!id.empty()) return;
    if (!fetch("https://api.entur.io/geocoder/v1/autocomplete?layers=venue&size=1&lang=no&text=" + urlEncode(name), body)) { failed = true; return; }
    if (parseStop(body, id, name)) changed = true;
  };
  stop(c.stopA, c.stopAName); stop(c.stopB, c.stopBName);
  if (changed) {
    std::lock_guard<std::mutex> l(app.lock);
    // Someone may have saved new settings meanwhile; only fill in what was looked up.
    if (app.cfg.place == c.place) { app.cfg.lat = c.lat; app.cfg.lon = c.lon; app.cfg.tz = c.tz; app.cfg.placeName = c.placeName; app.cfg.country = c.country; app.cfg.located = c.located; }
    app.cfg.stopA = c.stopA; app.cfg.stopB = c.stopB; app.cfg.stopAName = c.stopAName; app.cfg.stopBName = c.stopBName;
    app.joinError.clear();
    storeConfig();
    app.dirty = true;
  }
  return failed ? -1 : 86400;
}
static int jobWeather(int64_t now) {
  const Config c = config();
  if (!c.located) return 5;
  std::string body;
  Weather w;
  if (!fetch(weatherUrl(c), body) || !parseWeather(body, now, w)) return -1;
  std::lock_guard<std::mutex> l(app.lock);
  app.world.weather = w; app.dirty = true;
  return 1200;
}
static int jobPrices(int64_t now) {
  const Config c = config();
  if (c.priceArea.empty()) { std::lock_guard<std::mutex> l(app.lock); app.world.prices = {}; return 3600; }
  std::string body;
  Prices p;
  p.fetched = now;
  if (!fetch(pricesUrl(c, now), body) || !parsePrices(body, c.priceArea, p, false)) return -1;
  // Tomorrow's prices are published in the early afternoon.
  const std::string cet = posixTz("Europe/Oslo");
  const int hour = local(cet, now).hour;
  bool tomorrow = false;
  if (hour >= 13) tomorrow = fetch(pricesUrl(c, localMidnight(cet, now) + 36 * 3600), body) && parsePrices(body, c.priceArea, p, true);
  std::lock_guard<std::mutex> l(app.lock);
  app.world.prices = p; app.dirty = true;
  const int midnight = int(localMidnight(cet, localMidnight(cet, now) + 36 * 3600) - now) + 20;
  if (tomorrow) return midnight;
  if (hour >= 13) return std::min(1200, midnight);
  return std::min(midnight, int(localMidnight(cet, now) + 13 * 3600 + 600 - now) > 0 ? int(localMidnight(cet, now) + 13 * 3600 + 600 - now) : 600);
}
static int jobTrips(int64_t now) {
  const Config c = config();
  if (c.stopA.empty() || c.stopB.empty()) return 3600;
  bool home = false;
  const bool active = commuteWindow(c, now, home);
  if (!active) home = local(c.tz, now).hour >= 12;
  std::string body;
  Trips t;
  if (!fetch("https://api.entur.io/journey-planner/v3/graphql", body, tripsQuery(c, home)) || !parseTrips(body, now, home, t)) return -1;
  std::lock_guard<std::mutex> l(app.lock);
  app.world.trips = t; app.dirty = true;
  // Close to the wire while commuting, relaxed otherwise, and on time for the next window.
  if (active) return 60;
  const Civil l2 = local(c.tz, now);
  const int minute = l2.hour * 60 + l2.minute;
  int wait = 1800;
  for (int h : {c.outFrom, c.backFrom}) if (h * 60 > minute) wait = std::min(wait, (h * 60 - minute) * 60 + 5);
  return wait;
}
static int jobAurora(int64_t now) {
  const Config c = config();
  if (!c.located || std::fabs(c.lat) < 45) return 86400;
  std::string body;
  Aurora a;
  if (!fetch("https://services.swpc.noaa.gov/products/noaa-planetary-k-index-forecast.json", body) || !parseAurora(body, now, a)) return -1;
  std::lock_guard<std::mutex> l(app.lock);
  app.world.aurora = a;
  return 3 * 3600;
}
static int jobWarnings(int64_t now) {
  const Config c = config();
  const std::string url = c.located ? warningsUrl(c) : "";
  if (url.empty()) return 3600;
  std::string body;
  Warnings w;
  if (!fetch(url, body) || !parseWarnings(body, now, w)) return -1;
  std::lock_guard<std::mutex> l(app.lock);
  app.world.warnings = w; app.dirty = true;
  return 1800;
}
static int jobWatch(int64_t now) {
  const auto list = watchList(config().watch);
  static std::vector<int> misses;
  misses.resize(list.size());
  std::vector<Watch> r;
  for (size_t i = 0; i < list.size(); i++) {
    misses[i] = alive(list[i].second) ? 0 : misses[i] + 1;
    r.push_back({list[i].first, misses[i] >= 2, 0});            // one lost answer is not an outage
  }
  std::lock_guard<std::mutex> l(app.lock);
  for (Watch& x : r) {
    if (!x.down) continue;
    x.since = now;
    for (const Watch& o : app.world.watches) if (o.name == x.name && o.down) x.since = o.since;
  }
  bool changed = r.size() != app.world.watches.size();
  for (size_t i = 0; !changed && i < r.size(); i++) changed = r[i].down != app.world.watches[i].down;
  app.world.watches = r;
  if (changed) app.dirty = true;
  return list.empty() ? 3600 : 60;
}

struct Job { const char* name; int (*run)(int64_t); int64_t due; int fails; };
static Job jobs[] = {{"places", jobPlaces, 0, 0}, {"weather", jobWeather, 0, 0}, {"trips", jobTrips, 0, 0}, {"prices", jobPrices, 0, 0},
                     {"warnings", jobWarnings, 0, 0}, {"aurora", jobAurora, 0, 0}, {"watch", jobWatch, 0, 0}};

// ---------------------------------------------------------------- wifi

static void onSync(timeval* tv) {
  rtcWrite(tv->tv_sec);
  app.dirty = true;
  ESP_LOGI(TAG, "time synchronised");
}

static void onEvent(void*, esp_event_base_t base, int32_t id, void* data) {
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    const int why = static_cast<wifi_event_sta_disconnected_t*>(data)->reason;
    ESP_LOGW(TAG, "disconnected, reason %d", why);
    const int n = attempts++;
    if (app.link != Link::Setup && app.link != Link::None) app.link = n >= 3 ? Link::Failed : Link::Connecting;
    { std::lock_guard<std::mutex> l(app.lock);
      app.ip.clear(); app.world.online = false;
      if (app.link == Link::Setup) app.joinError = why == WIFI_REASON_NO_AP_FOUND || (why >= WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY && why <= WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD) ? "missing" : "password"; }
    reconnectAt = upMs() + std::min(60000, 1000 << std::min(n, 6));
    app.dirty = true;
  } else if (base == IP_EVENT && (id == IP_EVENT_STA_GOT_IP || id == IP_EVENT_ETH_GOT_IP)) {
    char b[16];
    esp_ip4addr_ntoa(&static_cast<ip_event_got_ip_t*>(data)->ip_info.ip, b, sizeof b);
    { std::lock_guard<std::mutex> l(app.lock); app.ip = b; app.world.online = true; app.joinError.clear(); }
    attempts = 0; reconnectAt = 0;
    app.link = Link::Online; app.dirty = true;
    ESP_LOGI(TAG, "online");
  }
}

// Answers every name with our own address so phones open the setup page by themselves.
static void dnsTask(void*) {
  const int s = socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in a = {};
  a.sin_family = AF_INET; a.sin_port = htons(53); a.sin_addr.s_addr = inet_addr("192.168.4.1");
  bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a);
  timeval tv = {1, 0};
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  uint8_t b[300];
  while (apOn) {
    sockaddr_in from; socklen_t l = sizeof from;
    const int n = recvfrom(s, b, sizeof b - 16, 0, reinterpret_cast<sockaddr*>(&from), &l);
    if (n < 17 || b[2] & 0x80) continue;
    int q = 12;
    while (q < n && b[q]) q += b[q] + 1;
    q += 5;
    if (q > n) continue;
    const bool a4 = b[q - 4] == 0 && b[q - 3] == 1;
    b[2] = 0x81; b[3] = 0x80; b[6] = 0; b[7] = a4; b[8] = b[9] = b[10] = b[11] = 0;
    int e = q;
    if (a4) { const uint8_t r[] = {0xC0, 12, 0, 1, 0, 1, 0, 0, 0, 30, 0, 4, 192, 168, 4, 1}; memcpy(b + q, r, sizeof r); e += sizeof r; }
    sendto(s, b, e, 0, reinterpret_cast<sockaddr*>(&from), l);
  }
  close(s);
  vTaskDelete(nullptr);
}

static void startSetup() {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
  static const char A[] = "23456789abcdefghjkmnpqrstuvwxyz";
  char name[16], pass[10];
  snprintf(name, sizeof name, "Utsyn-%02X%02X", mac[4], mac[5]);
  for (int i = 0; i < 9; i++) pass[i] = i == 4 ? '-' : A[esp_random() % (sizeof A - 1)];
  pass[9] = 0;
  wifi_config_t c = {};
  strcpy(reinterpret_cast<char*>(c.ap.ssid), name);
  strcpy(reinterpret_cast<char*>(c.ap.password), pass);
  c.ap.authmode = WIFI_AUTH_WPA2_PSK; c.ap.max_connection = 3; c.ap.channel = 6;
  { std::lock_guard<std::mutex> l(app.lock); app.apName = name; app.apPass = pass; }
  ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
  ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &c));
  ESP_ERROR_CHECK(esp_wifi_start());
  radioOn = apOn = true;
  app.link = Link::Setup; app.dirty = true;
  xTaskCreate(dnsTask, "dns", 4096, nullptr, 3, nullptr);
  ESP_LOGI(TAG, "setup network is up");
}

std::vector<std::string> netScan() {
  std::vector<std::string> v;
  if (esp_wifi_scan_start(nullptr, true) != ESP_OK) return v;
  uint16_t n = 24;
  std::vector<wifi_ap_record_t> r(n);
  if (esp_wifi_scan_get_ap_records(&n, r.data()) != ESP_OK) return v;
  for (int i = 0; i < n; i++) {
    const std::string s = reinterpret_cast<char*>(r[i].ssid);
    if (!s.empty() && std::find(v.begin(), v.end(), s) == v.end()) v.push_back(s);
  }
  return v;
}

bool netJoin(const std::string& ssid, const std::string& pass) {
  wifi_config_t c = {};
  if (ssid.empty() || ssid.size() > 32 || pass.size() > 63) return false;
  memcpy(c.sta.ssid, ssid.data(), ssid.size());
  memcpy(c.sta.password, pass.data(), pass.size());
  c.sta.threshold.authmode = pass.empty() ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA_PSK;
  c.sta.pmf_cfg.capable = true;
  c.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
  c.sta.scan_method = WIFI_ALL_CHANNEL_SCAN; c.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;   // the strongest of several access points
  c.sta.failure_retry_cnt = 2;                                  // one lost packet is not a wrong password
  { std::lock_guard<std::mutex> l(app.lock); app.joinError.clear(); }
  esp_wifi_disconnect();
  attempts = 0;
  if (esp_wifi_set_config(WIFI_IF_STA, &c) != ESP_OK) return false;
  return esp_wifi_connect() == ESP_OK;
}

void netForget() {
  wifi_config_t c = {};
  esp_wifi_set_config(WIFI_IF_STA, &c);
  vTaskDelay(pdMS_TO_TICKS(300));
  esp_restart();
}

static void netTask(void*) {
  bool sntp = false;
  int64_t apOff = 0;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(400));
    const int64_t up = upMs();
    const bool online = app.link == Link::Online;

    if (apOn && online) {                                       // joined: leave the page up long enough to say so
      if (!apOff) apOff = up + 12000;
      else if (up > apOff) { apOn = false; apOff = 0; esp_wifi_set_mode(WIFI_MODE_STA); app.dirty = true; }
    }
    if (!apOn && radioOn && !online && reconnectAt && up > reconnectAt) { reconnectAt = 0; esp_wifi_connect(); }

    bool saver;
    { std::lock_guard<std::mutex> l(app.lock); saver = app.cfg.saver; }
    const int64_t now = nowSec();
    int64_t soon = INT64_MAX;
    for (Job& j : jobs) soon = std::min(soon, j.due);
    if (app.refetch.exchange(false)) { for (Job& j : jobs) { j.due = 0; j.fails = 0; } soon = 0; }

    // On battery the radio only runs when something is due.
    if (saver && !apOn && !settingsOpen()) {
      if (radioOn && online && now && soon > now + 90 && up > 60000) { ESP_LOGI(TAG, "radio off"); radioOn = false; esp_wifi_stop(); app.link = Link::Connecting; reconnectAt = 0; continue; }
      if (!radioOn && soon <= now) { ESP_LOGI(TAG, "radio on"); radioOn = true; attempts = 0; esp_wifi_start(); esp_wifi_connect(); continue; }
    } else if (!radioOn) { radioOn = true; attempts = 0; esp_wifi_start(); esp_wifi_connect(); continue; }

    if (!online) continue;
    if (!sntp) {
      esp_sntp_config_t c = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
      c.sync_cb = onSync;
      esp_netif_sntp_init(&c);
      sntp = true;
    }
    if (!now) continue;                                         // everything below needs the time
    for (Job& j : jobs) {
      if (j.due > now) continue;
      const int64_t t0 = upMs();
      int next = j.run(now);
      if (next < 0) { j.fails++; next = std::min(900, 30 << std::min(j.fails, 5)); }
      else j.fails = 0;
      if (saver) next = std::max(next, next <= 60 ? 300 : 1800);   // gather the work into fewer wake-ups
      j.due = now + next;
      ESP_LOGI(TAG, "%s %s in %d ms, again in %d s", j.name, j.fails ? "failed" : "ok", int(upMs() - t0), next);
      if (app.refetch) break;
    }
  }
}

void netStart() {
  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());
  sta = esp_netif_create_default_wifi_sta();
  esp_netif_create_default_wifi_ap();
  esp_netif_set_hostname(sta, "utsyn");
  wifi_init_config_t c = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&c));
  ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onEvent, nullptr, nullptr));
  ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, onEvent, nullptr, nullptr));
  wifi_config_t w = {};
  esp_wifi_get_config(WIFI_IF_STA, &w);
#if CONFIG_UTSYN_USB_NET
  if (true) {                                                   // Wi-Fi is started but unused, so memory is as tight as it would be
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, onEvent, nullptr, nullptr));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    radioOn = true;
    app.link = Link::Connecting;
    usbNetStart();
  } else
#endif
  if (!w.sta.ssid[0]) startSetup();
  else {
    app.link = Link::Connecting;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    radioOn = true;
    esp_wifi_connect();
  }
  esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
  xTaskCreatePinnedToCore(netTask, "net", 10240, nullptr, 4, nullptr, 0);
}
