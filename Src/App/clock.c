#include "clock.h"

#include <stdio.h>

#include "bsp_system.h"
#include "display.h"
#include "epd_gfx.h"

/* Minute-resolution clock.
 *
 * A seconds display would need a real partial update, but this panel's 30-byte
 * factory LUT has no partial phase section: 0x22=0xFF runs a ~224 ms waveform
 * that only drives the border.  See Doc/开发调测记录.md §10.6.  So the page is
 * redrawn once per minute and pushed with a full update (~6.2 s). */

static uint8_t s_running;
static uint32_t s_base_ms;
static uint32_t s_base_sec;
static uint32_t s_last_minute;
static uint32_t s_ticks;
static uint32_t s_last_flush_ms;

static void clock_draw(uint32_t sec)
{
    int hh = (int)((sec / 3600U) % 24U);
    int mm = (int)((sec / 60U) % 60U);
    int16_t w = (int16_t)epd_gfx_width();
    int16_t h = (int16_t)epd_gfx_height();
    char text[8];
    int16_t text_w;

    epd_gfx_clear(EPD_COLOR_WHITE);
    epd_gfx_rect(0, 0, w, h, EPD_COLOR_BLACK);

    epd_gfx_utf8_string(8, 6, "电子钟", EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string((int16_t)(w - 8 - 9 * 6), 10, "2.13 INCH",
                   EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);

    snprintf(text, sizeof(text), "%02d:%02d", hh, mm);
    text_w = epd_gfx_utf8_width(text, 5);
    epd_gfx_utf8_string((int16_t)((w - text_w) / 2), 40, text,
                        EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 5);

    /* Thin rule under the time: gives the page some structure without
     * pretending to show seconds it cannot update. */
    epd_gfx_hline(20, 96, (int16_t)(w - 40), EPD_COLOR_BLACK);
    epd_gfx_string(20, 102, "HANS HOW  E-INK", EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
}

void clock_start(int hh, int mm, int ss)
{
    uint32_t sec = (uint32_t)((hh % 24) * 3600 + (mm % 60) * 60 + (ss % 60));

    s_base_sec = sec % 86400U;
    s_base_ms = bsp_millis();
    s_last_minute = s_base_sec / 60U;
    s_ticks = 0U;
    s_last_flush_ms = 0U;

    clock_draw(s_base_sec);
    (void)display_flush(&s_last_flush_ms);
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
    uint32_t minute;

    if (s_running == 0U) {
        return;
    }

    sec = (s_base_sec + (bsp_millis() - s_base_ms) / 1000U) % 86400U;
    minute = sec / 60U;
    if (minute == s_last_minute) {
        return;
    }
    s_last_minute = minute;

    clock_draw(sec);
    (void)display_flush(&s_last_flush_ms);
    s_ticks++;
}

uint32_t clock_ticks(void)
{
    return s_ticks;
}

uint32_t clock_last_flush_ms(void)
{
    return s_last_flush_ms;
}

void clock_now(int *hh, int *mm, int *ss)
{
    uint32_t sec = s_base_sec;

    if (s_running != 0U) {
        sec = (s_base_sec + (bsp_millis() - s_base_ms) / 1000U) % 86400U;
    }
    *hh = (int)((sec / 3600U) % 24U);
    *mm = (int)((sec / 60U) % 60U);
    *ss = (int)(sec % 60U);
}