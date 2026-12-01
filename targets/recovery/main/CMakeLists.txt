idf_component_register(
    SRCS "rc_main.cpp" "rc_config.cpp" "rc_net.cpp" "rc_update.cpp" "rc_http.cpp" "rc_espota.cpp"
    INCLUDE_DIRS "."
    REQUIRES esp_wifi esp_netif esp_event nvs_flash esp_http_server app_update esp_partition spi_flash
             esp_eth esp_driver_spi esp_driver_gpio esp_timer lwip
)
