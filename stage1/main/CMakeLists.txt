idf_component_register(SRCS "main.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_lcd esp_driver_spi esp_driver_ledc esp_driver_gpio esp_wifi esp_netif esp_event esp_http_server esp_timer app_update spi_flash esp_system)
