// A few words over USB, for testing and for taking screenshots. Needs the cable, so no password.
//   shot | key | boot | hold | demo N | demo off | status | scan | restart
#include <algorithm>
#include <cstdio>
#include <cstring>

#include "app.h"
#include "board.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_heap_caps.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#if CONFIG_UTSYN_USB_NET
constexpr int LINE = 2100, BUFFER = 8192;                        // whole network packets pass through
#else
constexpr int LINE = 64, BUFFER = 4096;
#endif

static const char* startReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power";
    case ESP_RST_SW: return "asked";
    case ESP_RST_USB: return "usb";
    case ESP_RST_PANIC: return "CRASH";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "HUNG";
    case ESP_RST_BROWNOUT: return "LOWPOWER";
    default: return "other";
  }
}

static void run(char* s) {
  if (!strcmp(s, "shot")) {
    static utsyn::Canvas c;
    { std::lock_guard<std::mutex> l(app.lock); c = app.shown; }
    std::string s = "SHOT ";
    for (uint8_t b : c.buf) { s += "0123456789abcdef"[b >> 4]; s += "0123456789abcdef"[b & 15]; }
    s += " END\n";
    for (size_t i = 0; i < s.size(); i += 512) usb_serial_jtag_write_bytes(s.data() + i, std::min<size_t>(512, s.size() - i), pdMS_TO_TICKS(500));
  } else if (!strcmp(s, "key")) app.press = 1;
  else if (!strcmp(s, "boot")) app.press = 2;
  else if (!strcmp(s, "hold")) app.press = 3;
  else if (!strncmp(s, "demo ", 5)) { app.demo = strcmp(s + 5, "off") ? atoi(s + 5) : -1; app.page = Page::Scene; app.dirty = true; }
  else if (!strcmp(s, "status")) {
    float t = 0, h = 0;
    const bool ok = readRoom(t, h);
    int down = 0;
    { std::lock_guard<std::mutex> l(app.lock); for (auto& x : app.world.watches) down += x.down; }
    printf("STATUS version=%s slot=%s start=%s up=%lld time=%lld rtc=%lld link=%d room=%d %.1fC %.0f%% battery=%dmV %d%% draw=%dms down=%d heap=%u min=%u psram=%u\n", version(), esp_ota_get_running_partition()->label, startReason(), (long long)upMs() / 1000,
           (long long)nowSec(), (long long)rtcRead(), int(app.link.load()), ok, t, h, batteryMillivolts(), batteryPercent(), app.drawMs.load(), down,
           unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)), unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)), unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
  } else if (!strcmp(s, "scan")) {                               // who is nearby, and how strong: is the problem the radio or the router?
    if (esp_wifi_scan_start(nullptr, true) == ESP_OK) {
      uint16_t n = 24;
      std::vector<wifi_ap_record_t> r(n);
      esp_wifi_scan_get_ap_records(&n, r.data());
      for (int i = 0; i < n; i++) printf("SCAN %d dBm channel %d %s\n", r[i].rssi, r[i].primary, reinterpret_cast<char*>(r[i].ssid));
    }
    printf("SCAN END\n");
#if CONFIG_UTSYN_USB_NET                                         // the test cannot read digits off the panel
  } else if (!strcmp(s, "pin")) { std::lock_guard<std::mutex> l(app.lock); printf("PIN %s\n", app.pin.c_str());
#endif
  } else if (!strcmp(s, "restart")) { fflush(stdout); esp_restart();
  } else if (*s) printf("shot | key | boot | hold | demo N | demo off | status | scan | restart\n");
  fflush(stdout);
}

static void task(void*) {
  static char line[LINE];
  int n = 0;
  for (;;) {
    char in[64];
    const int got = usb_serial_jtag_read_bytes(in, sizeof in, portMAX_DELAY);
    for (int i = 0; i < got; i++) {
      if (in[i] != '\r' && in[i] != '\n') { if (n < LINE - 1) line[n++] = in[i]; continue; }
      line[n] = 0; n = 0;
#if CONFIG_UTSYN_USB_NET
      if (*line == '~') { usbNetInput(line + 1); continue; }
#endif
      run(line);
    }
  }
}

void consoleStart() {
  usb_serial_jtag_driver_config_t c = {.tx_buffer_size = BUFFER, .rx_buffer_size = BUFFER / 4};
  if (usb_serial_jtag_driver_install(&c) != ESP_OK) return;
  usb_serial_jtag_vfs_use_driver();
  xTaskCreate(task, "console", 6144, nullptr, 2, nullptr);
}
