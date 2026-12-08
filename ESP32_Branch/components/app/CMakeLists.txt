idf_component_register(SRCS "app.c" "clock.c" "lunar.c" "lunar_table.c"
                    INCLUDE_DIRS "."
                    REQUIRES bsp epd wifi_prov esp_timer lwip)