// The page on the device: setup, settings, updates, and the small API for notes.
#include <algorithm>
#include <cstring>

#include "../../core/third_party/cJSON.h"
#include "app.h"
#include "esp_app_desc.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_app_format.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "utsyn/parse.h"

using namespace utsyn;
static const char* TAG = "web";
extern const char page_html[] asm("_binary_page_html_start");

static std::string header(httpd_req_t* r, const char* k) {
  char b[160];
  return httpd_req_get_hdr_value_str(r, k, b, sizeof b) == ESP_OK ? b : "";
}
static bool same(const std::string& a, const std::string& b) {   // constant time
  if (a.size() != b.size() || a.empty()) return false;
  int d = 0;
  for (size_t i = 0; i < a.size(); i++) d |= a[i] ^ b[i];
  return !d;
}
// Settings answer during setup, or while the code is on the screen and the caller knows it.
static bool mayConfigure(httpd_req_t* r) {
  if (app.link == Link::Setup) return true;
  if (!settingsOpen()) return false;
  std::lock_guard<std::mutex> l(app.lock);
  if (same(header(r, "X-Code"), app.pin)) return true;
  if (++app.pinMisses >= 10) { app.settingsUntil = 0; app.dirty = true; }
  return false;
}
static bool hasToken(httpd_req_t* r) {
  std::lock_guard<std::mutex> l(app.lock);
  return same(header(r, "Authorization"), "Bearer " + app.token);
}
static esp_err_t reply(httpd_req_t* r, const char* status, const std::string& json) {
  httpd_resp_set_status(r, status);
  httpd_resp_set_type(r, "application/json");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  return httpd_resp_send(r, json.data(), json.size());
}
static esp_err_t no(httpd_req_t* r) { return reply(r, "403 Forbidden", "{\"error\":\"locked\"}"); }
static bool body(httpd_req_t* r, std::string& s, size_t max = 4096) {
  if (!r->content_len || r->content_len > max) return false;
  s.resize(r->content_len);
  for (size_t n = 0; n < s.size();) {
    const int k = httpd_req_recv(r, &s[n], s.size() - n);
    if (k == HTTPD_SOCK_ERR_TIMEOUT) continue;
    if (k <= 0) return false;
    n += k;
  }
  return true;
}
static std::string print(cJSON* o) {
  char* s = cJSON_PrintUnformatted(o);
  std::string r = s ? s : "{}";
  cJSON_free(s); cJSON_Delete(o);
  return r;
}

static esp_err_t onPage(httpd_req_t* r) {
  httpd_resp_set_type(r, "text/html; charset=utf-8");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  httpd_resp_set_hdr(r, "X-Frame-Options", "DENY");
  return httpd_resp_sendstr(r, page_html);
}
static esp_err_t onOther(httpd_req_t* r, httpd_err_code_t) {     // captive portal probes land here
  if (app.link != Link::Setup) { httpd_resp_set_status(r, "404 Not Found"); return httpd_resp_sendstr(r, "Not found"); }
  httpd_resp_set_status(r, "302 Found");
  httpd_resp_set_hdr(r, "Location", "http://192.168.4.1/");
  return httpd_resp_send(r, "", 0);
}
static esp_err_t onStatus(httpd_req_t* r) {
  cJSON* o = cJSON_CreateObject();
  const Link k = app.link;
  cJSON_AddStringToObject(o, "link", k == Link::Setup ? "setup" : k == Link::Online ? "online" : k == Link::Failed ? "failed" : "connecting");
  cJSON_AddStringToObject(o, "version", version());
  cJSON_AddBoolToObject(o, "open", settingsOpen());
  std::lock_guard<std::mutex> l(app.lock);
  cJSON_AddStringToObject(o, "error", app.joinError.c_str());
  cJSON_AddStringToObject(o, "ip", app.ip.c_str());
  return reply(r, "200 OK", print(o));
}
static esp_err_t onScan(httpd_req_t* r) {
  if (app.link != Link::Setup) return no(r);
  cJSON* a = cJSON_CreateArray();
  for (auto& s : netScan()) cJSON_AddItemToArray(a, cJSON_CreateString(s.c_str()));
  return reply(r, "200 OK", print(a));
}
static void merge(const std::string& json) {                     // lock held
  Config c = app.cfg;
  if (!loadConfig(json, c)) return;
  // The web page never sends resolved values; what changed is looked up again.
  if (c.place != app.cfg.place) c.located = false;
  if (c.stopAName != app.cfg.stopAName) c.stopA.clear();
  if (c.stopBName != app.cfg.stopBName) c.stopB.clear();
  app.cfg = c;
  app.joinError.clear();
  app.world.trips = {};
  storeConfig();
  app.refetch = true; app.dirty = true;
}
static esp_err_t onWifi(httpd_req_t* r) {
  if (app.link != Link::Setup) return no(r);
  std::string b;
  if (!body(r, b)) return reply(r, "400 Bad Request", "{}");
  cJSON* o = cJSON_Parse(b.c_str());
  const cJSON *s = cJSON_GetObjectItem(o, "ssid"), *p = cJSON_GetObjectItem(o, "pass");
  const std::string ssid = cJSON_IsString(s) ? s->valuestring : "", pass = cJSON_IsString(p) ? p->valuestring : "";
  cJSON_Delete(o);
  { std::lock_guard<std::mutex> l(app.lock); merge(b); }
  return netJoin(ssid, pass) ? reply(r, "200 OK", "{}") : reply(r, "400 Bad Request", "{\"error\":\"wifi\"}");
}
static esp_err_t onGetConfig(httpd_req_t* r) {
  if (!mayConfigure(r)) return no(r);
  std::lock_guard<std::mutex> l(app.lock);
  cJSON* o = cJSON_Parse(saveConfig(app.cfg).c_str());
  cJSON_AddStringToObject(o, "token", app.token.c_str());
  cJSON_AddStringToObject(o, "error", app.joinError.c_str());
  return reply(r, "200 OK", print(o));
}
static esp_err_t onSetConfig(httpd_req_t* r) {
  if (!mayConfigure(r)) return no(r);
  std::string b;
  if (!body(r, b)) return reply(r, "400 Bad Request", "{}");
  std::lock_guard<std::mutex> l(app.lock);
  app.settingsUntil = upMs() + 600000;
  merge(b);
  return reply(r, "200 OK", "{}");
}
static esp_err_t onNote(httpd_req_t* r) {
  if (!hasToken(r)) return reply(r, "401 Unauthorized", "{\"error\":\"token\"}");
  std::string b;
  Note n;
  if (!nowSec()) return reply(r, "503 Service Unavailable", "{\"error\":\"time\"}");
  if (!body(r, b, 2048) || !parseNote(b, nowSec(), n)) return reply(r, "400 Bad Request", "{\"error\":\"json\"}");
  std::lock_guard<std::mutex> l(app.lock);
  auto& v = app.world.notes;
  v.erase(std::remove_if(v.begin(), v.end(), [&](const Note& x) { return x.id == n.id || x.until <= nowSec(); }), v.end());
  if (n.until > nowSec()) { if (v.size() >= 12) v.erase(v.begin()); v.push_back(n); }
  app.dirty = true;
  return reply(r, "200 OK", "{}");
}
static esp_err_t onScreen(httpd_req_t* r) {                      // 1-bit BMP of what is on the panel
  if (!hasToken(r) && !mayConfigure(r)) return no(r);
  static uint8_t b[62 + 52 * H];
  memset(b, 0, sizeof b);
  auto u32 = [](int at, uint32_t v) { memcpy(b + at, &v, 4); };
  b[0] = 'B'; b[1] = 'M'; u32(2, sizeof b); u32(10, 62); u32(14, 40); u32(18, W); u32(22, H); b[26] = 1; b[28] = 1; u32(34, 52 * H); u32(46, 2);
  u32(54, 0xFFFFFF); u32(58, 0x000000);
  { std::lock_guard<std::mutex> l(app.lock); for (int y = 0; y < H; y++) memcpy(b + 62 + (H - 1 - y) * 52, app.shown.buf + y * 50, 50); }
  httpd_resp_set_type(r, "image/bmp");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  return httpd_resp_send(r, reinterpret_cast<char*>(b), sizeof b);
}
static esp_err_t onUpdate(httpd_req_t* r) {
  if (app.link == Link::Setup || !mayConfigure(r)) return no(r);
  const esp_partition_t* to = esp_ota_get_next_update_partition(nullptr);
  if (!to || r->content_len < 100000 || r->content_len > to->size) return reply(r, "400 Bad Request", "{\"error\":\"size\"}");
  static uint8_t buf[4096];
  // Look at the header before erasing anything: right chip, right project.
  size_t have = 0, done = 0;
  while (have < 512) {
    const int k = httpd_req_recv(r, reinterpret_cast<char*>(buf) + have, 512 - have);
    if (k == HTTPD_SOCK_ERR_TIMEOUT) continue;
    if (k <= 0) return ESP_FAIL;
    have += k;
  }
  const auto* h = reinterpret_cast<esp_image_header_t*>(buf);
  const auto* d = reinterpret_cast<esp_app_desc_t*>(buf + sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t));
  if (h->magic != ESP_IMAGE_HEADER_MAGIC || h->chip_id != ESP_CHIP_ID_ESP32S3 || d->magic_word != ESP_APP_DESC_MAGIC_WORD || strncmp(d->project_name, "utsyn", 32))
    return reply(r, "400 Bad Request", "{\"error\":\"image\"}");
  esp_ota_handle_t ota;
  if (esp_ota_begin(to, OTA_WITH_SEQUENTIAL_WRITES, &ota) != ESP_OK) return reply(r, "500 Internal Server Error", "{\"error\":\"flash\"}");
  for (;;) {
    if (esp_ota_write(ota, buf, have) != ESP_OK) { esp_ota_abort(ota); return reply(r, "500 Internal Server Error", "{\"error\":\"flash\"}"); }
    done += have;
    if (done >= r->content_len) break;
    int k;
    while ((k = httpd_req_recv(r, reinterpret_cast<char*>(buf), std::min(sizeof buf, r->content_len - done))) == HTTPD_SOCK_ERR_TIMEOUT) {}
    if (k <= 0) { esp_ota_abort(ota); ESP_LOGW(TAG, "update was cut off"); return ESP_FAIL; }
    have = k;
  }
  if (esp_ota_end(ota) != ESP_OK || esp_ota_set_boot_partition(to) != ESP_OK) return reply(r, "400 Bad Request", "{\"error\":\"checksum\"}");
  reply(r, "200 OK", "{}");
  ESP_LOGI(TAG, "update written, restarting");
  vTaskDelay(pdMS_TO_TICKS(700));
  esp_restart();
  return ESP_OK;
}

void webStart() {
  httpd_config_t c = HTTPD_DEFAULT_CONFIG();
  c.stack_size = 9216; c.max_uri_handlers = 12; c.lru_purge_enable = true; c.recv_wait_timeout = 8;
  httpd_handle_t s;
  ESP_ERROR_CHECK(httpd_start(&s, &c));
  auto on = [&](const char* path, httpd_method_t m, esp_err_t (*f)(httpd_req_t*)) {
    httpd_uri_t u = {};
    u.uri = path; u.method = m; u.handler = f;
    ESP_ERROR_CHECK(httpd_register_uri_handler(s, &u));
  };
  on("/", HTTP_GET, onPage); on("/api/status", HTTP_GET, onStatus); on("/api/scan", HTTP_GET, onScan); on("/api/wifi", HTTP_POST, onWifi);
  on("/api/config", HTTP_GET, onGetConfig); on("/api/config", HTTP_POST, onSetConfig);
  on("/api/note", HTTP_POST, onNote); on("/api/screen.bmp", HTTP_GET, onScreen); on("/api/update", HTTP_POST, onUpdate);
  httpd_register_err_handler(s, HTTPD_404_NOT_FOUND, onOther);
}
