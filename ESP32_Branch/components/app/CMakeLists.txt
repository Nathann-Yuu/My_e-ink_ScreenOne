idf_component_register(SRCS "app.c" "app_http.c" "clock.c" "countdown.c" "lunar.c" "lunar_table.c" "segfont.c"
                    INCLUDE_DIRS "."
                    REQUIRES bsp epd wifi_prov esp_timer lwip esp_http_server nvs_flash)