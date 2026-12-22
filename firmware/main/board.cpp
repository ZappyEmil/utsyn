#include "board.h"

#include <algorithm>
#include <mutex>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "utsyn/clock.h"

static const char* TAG = "board";
static i2c_master_dev_handle_t shtc3, rtc;
static adc_oneshot_unit_handle_t adc;
static adc_cali_handle_t cali;
static std::mutex bus;

void boardInit() {
  gpio_config_t io = {};
  io.mode = GPIO_MODE_INPUT; io.pull_up_en = GPIO_PULLUP_ENABLE;
  io.pin_bit_mask = 1ULL << 18 | 1ULL << 0;
  ESP_ERROR_CHECK(gpio_config(&io));
  gpio_config_t amp = {};                                      // keep the speaker amplifier off
  amp.mode = GPIO_MODE_OUTPUT; amp.pin_bit_mask = 1ULL << 46;
  ESP_ERROR_CHECK(gpio_config(&amp));
  gpio_set_level(GPIO_NUM_46, 0);

  i2c_master_bus_config_t b = {};
  b.i2c_port = I2C_NUM_0; b.sda_io_num = GPIO_NUM_13; b.scl_io_num = GPIO_NUM_14;
  b.clk_source = I2C_CLK_SRC_DEFAULT; b.glitch_ignore_cnt = 7; b.flags.enable_internal_pullup = true;
  i2c_master_bus_handle_t h;
  ESP_ERROR_CHECK(i2c_new_master_bus(&b, &h));
  i2c_device_config_t d = {};
  d.dev_addr_length = I2C_ADDR_BIT_LEN_7; d.scl_speed_hz = 100000;
  d.device_address = 0x70; ESP_ERROR_CHECK(i2c_master_bus_add_device(h, &d, &shtc3));
  d.device_address = 0x51; ESP_ERROR_CHECK(i2c_master_bus_add_device(h, &d, &rtc));

  adc_oneshot_unit_init_cfg_t u = {};
  u.unit_id = ADC_UNIT_1;
  ESP_ERROR_CHECK(adc_oneshot_new_unit(&u, &adc));
  adc_oneshot_chan_cfg_t ch = {};
  ch.atten = ADC_ATTEN_DB_12; ch.bitwidth = ADC_BITWIDTH_12;
  ESP_ERROR_CHECK(adc_oneshot_config_channel(adc, ADC_CHANNEL_3, &ch));
  adc_cali_curve_fitting_config_t c = {};
  c.unit_id = ADC_UNIT_1; c.chan = ADC_CHANNEL_3; c.atten = ADC_ATTEN_DB_12; c.bitwidth = ADC_BITWIDTH_12;
  if (adc_cali_create_scheme_curve_fitting(&c, &cali) != ESP_OK) cali = nullptr;
}

bool keyDown() { return !gpio_get_level(GPIO_NUM_18); }
bool bootDown() { return !gpio_get_level(GPIO_NUM_0); }

static uint8_t crc8(const uint8_t* p) {
  uint8_t c = 0xFF;
  for (int i = 0; i < 2; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = c & 0x80 ? uint8_t(c << 1 ^ 0x31) : uint8_t(c << 1); }
  return c;
}
bool readRoom(float& t, float& h) {
  std::lock_guard<std::mutex> l(bus);
  auto cmd = [](uint16_t c) { const uint8_t b[2] = {uint8_t(c >> 8), uint8_t(c)}; return i2c_master_transmit(shtc3, b, 2, 100) == ESP_OK; };
  uint8_t r[6];
  if (!cmd(0x3517)) return false;                              // wake
  vTaskDelay(pdMS_TO_TICKS(2));
  bool ok = cmd(0x7866);                                       // measure, temperature first
  vTaskDelay(pdMS_TO_TICKS(16));
  ok = ok && i2c_master_receive(shtc3, r, 6, 100) == ESP_OK;
  cmd(0xB098);                                                 // sleep
  if (!ok || crc8(r) != r[2] || crc8(r + 3) != r[5]) return false;
  t = -45 + 175 * float(r[0] << 8 | r[1]) / 65536;
  h = 100 * float(r[3] << 8 | r[4]) / 65536;
  return true;
}

static int bcd(uint8_t v) { return (v >> 4) * 10 + (v & 15); }
static uint8_t toBcd(int v) { return uint8_t(v / 10 << 4 | v % 10); }
int64_t rtcRead() {
  std::lock_guard<std::mutex> l(bus);
  const uint8_t reg = 0x04;
  uint8_t r[7];
  if (i2c_master_transmit_receive(rtc, &reg, 1, r, 7, 100) != ESP_OK || r[0] & 0x80) return 0;   // bit 7: oscillator stopped
  const int y = 2000 + bcd(r[6]), mo = bcd(r[5] & 0x1F), d = bcd(r[3] & 0x3F);
  if (y < 2026 || mo < 1 || mo > 12 || d < 1) return 0;
  return utsyn::daysFromCivil(y, mo, d) * 86400 + bcd(r[2] & 0x3F) * 3600 + bcd(r[1] & 0x7F) * 60 + bcd(r[0] & 0x7F);
}
void rtcWrite(int64_t t) {
  std::lock_guard<std::mutex> l(bus);
  const utsyn::Civil c = utsyn::local("UTC0", t);
  const uint8_t b[8] = {0x04, toBcd(c.second), toBcd(c.minute), toBcd(c.hour), toBcd(c.day), uint8_t(c.weekday), toBcd(c.month), toBcd(c.year % 100)};
  if (i2c_master_transmit(rtc, b, 8, 100) != ESP_OK) ESP_LOGW(TAG, "clock chip did not answer");
}

int batteryMillivolts() {
  int sum = 0, n = 0;
  for (int i = 0; i < 16; i++) {
    int raw, mv;
    if (cali && adc_oneshot_read(adc, ADC_CHANNEL_3, &raw) == ESP_OK && adc_cali_raw_to_voltage(cali, raw, &mv) == ESP_OK) { sum += mv; n++; }
  }
  return n ? sum * 3 / n : 0;                                  // the board divides the cell voltage by three
}
int batteryPercent() {
  static const int V[] = {3300, 3500, 3600, 3680, 3740, 3790, 3850, 3930, 4020, 4100, 4180};   // resting voltage, 0..100 %
  const int mv = batteryMillivolts();
  if (mv < 2700) return -1;
  if (mv <= V[0]) return 0;
  for (int i = 1; i < 11; i++) if (mv < V[i]) return (i - 1) * 10 + (mv - V[i - 1]) * 10 / (V[i] - V[i - 1]);
  return 100;
}
