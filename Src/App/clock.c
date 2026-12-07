#include "clock.h"

#include <stdio.h>

#include "bsp_system.h"
#include "display.h"
#include "epd_gfx.h"

/* Partial updates leave a little ghosting; rebuild the baseline every so
 * often.  One full update costs about 6 s, so keep it infrequent. */
#define CLOCK_FULL_REFRESH_S 600U

static uint8_t s_running;
static uint32_t s_base_ms;
static uint32_t s_base_sec;
static uint32_t s_last_sec;

static void clock_draw(uint32_t sec)
{
    int hh = (int)((sec / 3600U) % 24U);
    int mm = (int)((sec / 60U) % 60U);
    int ss = (int)(sec % 60U);
    int16_t w = (int16_t)epd_gfx_width();
    int16_t h = (int16_t)epd_gfx_height();
    char text[16];
    int16_t text_w;
    int16_t fill;

    epd_gfx_clear(EPD_COLOR_WHITE);
    epd_gfx_rect(0, 0, w, h, EPD_COLOR_BLACK);

    epd_gfx_utf8_string(8, 6, "电子钟", EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string((int16_t)(w - 8 - 9 * 6), 10, "2.13 INCH",
                   EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);

    snprintf(text, sizeof(text), "%02d:%02d:%02d", hh, mm, ss);
    text_w = epd_gfx_utf8_width(text, 4);
    epd_gfx_utf8_string((int16_t)((w - text_w) / 2), 42, text,
                        EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 4);

    /* Seconds bar: gives every second a visible change even if the digit
     * positions happen to overlap. */
    epd_gfx_rect(10, 100, (int16_t)(w - 20), 12, EPD_COLOR_BLACK);
    fill = (int16_t)(((int32_t)(w - 24) * ss) / 59);
    if (fill > 0) {
        epd_gfx_fill_rect(12, 102, fill, 8, EPD_COLOR_BLACK);
    }
}

void clock_start(int hh, int mm, int ss)
{
    uint32_t sec = (uint32_t)((hh % 24) * 3600 + (mm % 60) * 60 + (ss % 60));

    s_base_sec = sec % 86400U;
    s_base_ms = bsp_millis();
    s_last_sec = s_base_sec;

    clock_draw(s_base_sec);
    (void)display_baseline(NULL);
    s_running = 1U;
}

void clock_stop(void)
{
    s_running = 0U;
}

uint8_t clock_running(void)
{
    return s_running;
}

void clock_poll(void)
{
    uint32_t sec;

    if (s_running == 0U) {
        return;
    }

    sec = (s_base_sec + (bsp_millis() - s_base_ms) / 1000U) % 86400U;
    if (sec == s_last_sec) {
        return;
    }
    s_last_sec = sec;

    clock_draw(sec);
    if ((sec % CLOCK_FULL_REFRESH_S) == 0U) {
        (void)display_baseline(NULL);
    } else {
        (void)display_flush_partial(NULL);
    }
}