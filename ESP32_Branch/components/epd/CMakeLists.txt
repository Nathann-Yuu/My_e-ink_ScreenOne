idf_component_register(SRCS "epd.c" "epd_gfx.c" "epd_font.c" "epd_cnfont.c"
                    INCLUDE_DIRS "."
                    REQUIRES bsp freertos)