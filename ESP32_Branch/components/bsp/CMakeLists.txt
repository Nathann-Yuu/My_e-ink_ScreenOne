idf_component_register(SRCS "bsp_system.c" "bsp_epd_port.c" "bsp_led.c"
                    INCLUDE_DIRS "."
                    REQUIRES spi_flash
                    PRIV_REQUIRES esp_driver_spi esp_driver_gpio esp_timer)