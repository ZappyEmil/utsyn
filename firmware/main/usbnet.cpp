// Test builds only: Ethernet frames as lines of base64 over the USB console. tools/usbnet.py is the other end.
#include "sdkconfig.h"
#if CONFIG_UTSYN_USB_NET
#include <cstdlib>
#include <cstring>

#include "app.h"
#include "driver/usb_serial_jtag.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "mbedtls/base64.h"

static esp_netif_t* nic;

static esp_err_t transmit(void*, void* data, size_t len) {
  static char line[2100];                                        // only called from the lwIP task
  size_t n = 0;
  line[0] = '~';
  if (mbedtls_base64_encode(reinterpret_cast<unsigned char*>(line) + 1, sizeof line - 3, &n, static_cast<unsigned char*>(data), len)) return ESP_FAIL;
  line[n + 1] = '\n';
  return usb_serial_jtag_write_bytes(line, n + 2, pdMS_TO_TICKS(200)) ? ESP_OK : ESP_FAIL;
}

void usbNetInput(const char* s) {
  size_t n = 0;
  auto* b = static_cast<unsigned char*>(malloc(1600));
  if (b && nic && !mbedtls_base64_decode(b, 1600, &n, reinterpret_cast<const unsigned char*>(s), strlen(s)) && n) esp_netif_receive(nic, b, n, b);
  else free(b);
}

void usbNetStart() {
  static esp_netif_ip_info_t ip;
  esp_netif_str_to_ip4("10.77.0.2", &ip.ip); esp_netif_str_to_ip4("10.77.0.1", &ip.gw); esp_netif_str_to_ip4("255.255.255.0", &ip.netmask);
  esp_netif_inherent_config_t base = ESP_NETIF_INHERENT_DEFAULT_ETH();
  base.flags = ESP_NETIF_FLAG_AUTOUP; base.ip_info = &ip; base.if_key = "USB"; base.if_desc = "usb"; base.route_prio = 200;
  esp_netif_config_t c = {.base = &base, .driver = nullptr, .stack = ESP_NETIF_NETSTACK_DEFAULT_ETH};
  nic = esp_netif_new(&c);
  esp_netif_driver_ifconfig_t d = {};
  d.handle = &nic; d.transmit = transmit; d.driver_free_rx_buffer = [](void*, void* b) { free(b); };
  ESP_ERROR_CHECK(esp_netif_set_driver_config(nic, &d));
  uint8_t mac[6] = {2, 0, 0, 0x77, 0, 2};
  ESP_ERROR_CHECK(esp_netif_set_mac(nic, mac));
  esp_netif_action_start(nic, nullptr, 0, nullptr);
  esp_netif_dns_info_t dns = {};
  dns.ip.u_addr.ip4 = ip.gw; dns.ip.type = ESP_IPADDR_TYPE_V4;
  esp_netif_set_dns_info(nic, ESP_NETIF_DNS_MAIN, &dns);
  esp_netif_action_connected(nic, nullptr, 0, nullptr);
  ip_event_got_ip_t got = {};                                    // a fixed address does not announce itself
  got.esp_netif = nic; got.ip_info = ip;
  esp_event_post(IP_EVENT, IP_EVENT_ETH_GOT_IP, &got, sizeof got, portMAX_DELAY);
}
#endif
