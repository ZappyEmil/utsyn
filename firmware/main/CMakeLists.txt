idf_component_register(
    SRCS "main.cpp" "panel.cpp" "board.cpp" "net.cpp" "web.cpp" "console.cpp" "usbnet.cpp"
    INCLUDE_DIRS "." "../../sim"
    EMBED_TXTFILES "page.html"
    PRIV_REQUIRES core driver esp_driver_spi esp_driver_i2c esp_driver_gpio esp_driver_usb_serial_jtag esp_adc
                  esp_wifi esp_event esp_netif nvs_flash esp_http_client esp_http_server esp-tls mbedtls
                  app_update esp_app_format esp_timer esp_pm lwip)
