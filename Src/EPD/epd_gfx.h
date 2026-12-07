#ifndef EPD_GFX_H
#define EPD_GFX_H

#include <stdint.h>

#include "epd.h"

#define EPD_GFX_TRANSPARENT 0xFFU

typedef enum {
    EPD_ROT_0 = 0,
    EPD_ROT_90 = 90,
    EPD_ROT_180 = 180,
    EPD_ROT_270 = 270,
} epd_rotation_t;

void epd_gfx_init(void);
void epd_gfx_set_rotation(epd_rotation_t rotation);
epd_rotation_t epd_gfx_rotation(void);
uint16_t epd_gfx_width(void);
uint16_t epd_gfx_height(void);
uint8_t *epd_gfx_framebuffer(void);

void epd_gfx_clear(uint8_t color);
void epd_gfx_set_pixel(int16_t x, int16_t y, uint8_t color);
uint8_t epd_gfx_get_pixel(int16_t x, int16_t y);
void epd_gfx_hline(int16_t x, int16_t y, int16_t width, uint8_t color);
void epd_gfx_vline(int16_t x, int16_t y, int16_t height, uint8_t color);
void epd_gfx_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t color);
void epd_gfx_rect(int16_t x, int16_t y, int16_t width, int16_t height, uint8_t color);
void epd_gfx_fill_rect(int16_t x, int16_t y, int16_t width, int16_t height, uint8_t color);
void epd_gfx_bitmap(int16_t x, int16_t y, int16_t width, int16_t height, const uint8_t *bitmap, uint8_t fg, uint8_t bg);
void epd_gfx_char(int16_t x, int16_t y, char ch, uint8_t color, uint8_t bg, uint8_t scale);
void epd_gfx_string(int16_t x, int16_t y, const char *text, uint8_t color, uint8_t bg, uint8_t scale);

/* UTF-8 text: ASCII uses the 5x7 font, other codepoints use the 16x16 Chinese
 * subset baked in by Tools/mkfont.py (unknown characters render as '?').
 * Returns the advance width in pixels. */
int16_t epd_gfx_utf8_string(int16_t x, int16_t y, const char *text,
                            uint8_t color, uint8_t bg, uint8_t scale);
int16_t epd_gfx_utf8_width(const char *text, uint8_t scale);

void epd_gfx_flush(void);
void epd_gfx_flush_partial(void);
void epd_gfx_flush_base(void);

/* 1 when the framebuffer has changed since the last flush. */
uint8_t epd_gfx_dirty(void);

/* Force the next flush to run, e.g. after a diagnostic wrote panel RAM
 * behind the framebuffer's back. */
void epd_gfx_invalidate(void);

/* Clear the dirty flag without refreshing (the caller already pushed the
 * framebuffer through a partial-update path). */
void epd_gfx_mark_flushed(void);

#endif /* EPD_GFX_H */