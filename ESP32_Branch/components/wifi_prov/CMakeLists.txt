idf_component_register(SRCS "wifi_prov.c"
                    INCLUDE_DIRS "."
                    REQUIRES esp_wifi esp_event esp_netif nvs_flash
                             esp_http_server console esp_driver_uart lwip)