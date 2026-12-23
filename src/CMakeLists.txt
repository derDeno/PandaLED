idf_component_register(
    SRCS "app_main.cpp" "device.cpp" "network.cpp" "web.cpp" "printer.cpp"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_gpio esp_driver_ledc esp_driver_spi esp_timer efuse spi_flash
             esp_wifi esp_netif esp_http_server nvs_flash app_update esp_app_format
             esp_event esp_system mbedtls lwip esp_hw_support
)
