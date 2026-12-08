idf_component_register(SRCS "wifi_prov.c"
                    INCLUDE_DIRS "."
                    EMBED_FILES "web_page.html"
                    REQUIRES esp_wifi esp_event esp_netif nvs_flash
                             esp_http_server console esp_driver_uart lwip epd
                    PRIV_REQUIRES esp_timer)