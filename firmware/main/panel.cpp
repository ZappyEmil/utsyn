// Register sequence from Waveshare's example for this board (Apache-2.0, see NOTICE).
#include "panel.h"

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

using namespace utsyn;

static constexpr gpio_num_t DC = GPIO_NUM_5, SCK = GPIO_NUM_11, MOSI = GPIO_NUM_12, CS = GPIO_NUM_40, RST = GPIO_NUM_41;
static spi_device_handle_t dev;
static uint8_t* frame;

static void send(bool data, const uint8_t* p, size_t n) {
  if (!n) return;
  gpio_set_level(DC, data);
  spi_transaction_t t = {};
  t.length = n * 8;
  t.tx_buffer = p;
  ESP_ERROR_CHECK(spi_device_transmit(dev, &t));
}
static void cmd(uint8_t c, std::initializer_list<uint8_t> args = {}) {
  send(false, &c, 1);
  send(true, args.begin(), args.size());
}

void panelInit() {
  gpio_config_t io = {};
  io.mode = GPIO_MODE_OUTPUT;
  io.pin_bit_mask = 1ULL << DC | 1ULL << RST;
  ESP_ERROR_CHECK(gpio_config(&io));
  spi_bus_config_t bus = {};
  bus.mosi_io_num = MOSI; bus.miso_io_num = -1; bus.sclk_io_num = SCK; bus.quadwp_io_num = bus.quadhd_io_num = -1;
  bus.max_transfer_sz = sizeof(Canvas::buf);
  ESP_ERROR_CHECK(spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO));
  spi_device_interface_config_t d = {};
  d.clock_speed_hz = 10 * 1000 * 1000; d.spics_io_num = CS; d.queue_size = 1;
  ESP_ERROR_CHECK(spi_bus_add_device(SPI3_HOST, &d, &dev));
  frame = static_cast<uint8_t*>(heap_caps_malloc(sizeof(Canvas::buf), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
  ESP_ERROR_CHECK(frame ? ESP_OK : ESP_ERR_NO_MEM);

  gpio_set_level(RST, 1); vTaskDelay(pdMS_TO_TICKS(50));
  gpio_set_level(RST, 0); vTaskDelay(pdMS_TO_TICKS(20));
  gpio_set_level(RST, 1); vTaskDelay(pdMS_TO_TICKS(50));
  cmd(0xD6, {0x17, 0x02});                                     // NVM load
  cmd(0xD1, {0x01});                                           // booster on
  cmd(0xC0, {0x11, 0x04});                                     // gate voltage
  cmd(0xC1, {0x69, 0x69, 0x69, 0x69});                         // source voltages
  cmd(0xC2, {0x19, 0x19, 0x19, 0x19});
  cmd(0xC4, {0x4B, 0x4B, 0x4B, 0x4B});
  cmd(0xC5, {0x19, 0x19, 0x19, 0x19});
  cmd(0xD8, {0x80, 0xE9});                                     // oscillator
  cmd(0xB2, {0x02});                                           // frame rate
  cmd(0xB3, {0xE5, 0xF6, 0x05, 0x46, 0x77, 0x77, 0x77, 0x77, 0x76, 0x45});
  cmd(0xB4, {0x05, 0x46, 0x77, 0x77, 0x77, 0x77, 0x76, 0x45});
  cmd(0x62, {0x32, 0x03, 0x1F});
  cmd(0xB7, {0x13});
  cmd(0xB0, {0x64});                                           // 400 gate lines
  cmd(0x11); vTaskDelay(pdMS_TO_TICKS(200));                   // sleep out
  cmd(0xC9, {0x00});
  cmd(0x36, {0x48});                                           // scan direction
  cmd(0x3A, {0x11});                                           // one bit per pixel
  cmd(0xB9, {0x20});
  cmd(0xB8, {0x29});
  cmd(0x21);
  cmd(0x2A, {0x12, 0x2A});
  cmd(0x2B, {0x00, 0xC7});
  cmd(0x35, {0x00});
  cmd(0xD0, {0xFF});
  cmd(0x38);                                                   // high power mode
  cmd(0x29);
}

void panelShow(const Canvas& c) {
  // One byte covers 2 columns by 4 rows, counted from the bottom. A set bit is white.
  for (int x = 0; x < W; x += 2)
    for (int b = 0; b < H / 4; b++) {
      uint8_t v = 0;
      for (int j = 0; j < 4; j++) {
        const int y = H - 1 - (b * 4 + j);
        v = v << 2 | (c.get(x, y) ? 0 : 2) | (c.get(x + 1, y) ? 0 : 1);
      }
      frame[x / 2 * (H / 4) + b] = v;
    }
  cmd(0x2A, {0x12, 0x2A});
  cmd(0x2B, {0x00, 0xC7});
  cmd(0x2C);
  send(true, frame, sizeof c.buf);
}
