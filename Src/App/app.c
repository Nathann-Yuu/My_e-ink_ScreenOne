#include "app.h"

#include <stddef.h>

#include "bsp_led.h"
#include "bsp_system.h"
#include "clock.h"
#include "display.h"
#include "epd.h"
#include "epd_gfx.h"

void app_init(void)
{
    bsp_led_set(1U);
    epd_init(EPD_REFRESH_FULL);
    display_init();
    epd_gfx_set_rotation(EPD_ROT_90);
    bsp_led_set(0U);
}

void app_draw_demo(void)
{
    epd_gfx_clear(EPD_COLOR_WHITE);

    epd_gfx_rect(0, 0, (int16_t)epd_gfx_width(), (int16_t)epd_gfx_height(), EPD_COLOR_BLACK);
    epd_gfx_fill_rect(2, 2, (int16_t)(epd_gfx_width() - 4), 22, EPD_COLOR_BLACK);
    epd_gfx_string(8, 5, "HANS HOW 2.13 E-INK", EPD_COLOR_WHITE, EPD_GFX_TRANSPARENT, 2);

    epd_gfx_string(8, 32, "Panel : 2.13 inch, 250 x 122", EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 43, "Driver: SSD1675B, SPI mode 0", EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 54, "MCU   : STM32G431CBU6", EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 65, "SCK PA5  MOSI PA7  CS PA4", EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 76, "DC  PC4  RST PA6  BUSY PA3", EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 87, "USB : CDC console at 170 MHz", EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 100, "Cmd : help  img  text", EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
}

void app_run(void)
{
    app_draw_demo();
    (void)display_flush(NULL);
}

void app_poll(void)
{
    clock_poll();
}