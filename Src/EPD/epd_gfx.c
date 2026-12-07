#include "epd_gfx.h"

#include <string.h>

#include "epd_cnfont.h"
#include "epd_font.h"

#define EPD_GFX_CELL_WIDTH 6U
#define EPD_GFX_CELL_HEIGHT 8U

static uint8_t s_framebuffer[EPD_BUFFER_SIZE];
static epd_rotation_t s_rotation = EPD_ROT_90;
/* Set whenever a pixel actually changes; cleared by a flush.  Lets the display
 * layer skip the ~6 s waveform when the host re-sends identical content. */
static uint8_t s_dirty = 1U;

static void epd_gfx_to_native(int16_t x, int16_t y, int16_t *nx, int16_t *ny)
{
    switch (s_rotation) {
    case EPD_ROT_90:
        *nx = y;
        *ny = (int16_t)(EPD_PANEL_HEIGHT - 1 - x);
        break;
    case EPD_ROT_180:
        *nx = (int16_t)(EPD_PANEL_WIDTH - 1 - x);
        *ny = (int16_t)(EPD_PANEL_HEIGHT - 1 - y);
        break;
    case EPD_ROT_270:
        *nx = (int16_t)(EPD_PANEL_WIDTH - 1 - y);
        *ny = x;
        break;
    case EPD_ROT_0:
    default:
        *nx = x;
        *ny = y;
        break;
    }
}

void epd_gfx_init(void)
{
    s_rotation = EPD_ROT_90;
    epd_gfx_clear(EPD_COLOR_WHITE);
}

void epd_gfx_set_rotation(epd_rotation_t rotation)
{
    s_rotation = rotation;
}

epd_rotation_t epd_gfx_rotation(void)
{
    return s_rotation;
}

uint16_t epd_gfx_width(void)
{
    if (s_rotation == EPD_ROT_90 || s_rotation == EPD_ROT_270) {
        return EPD_PANEL_HEIGHT;
    }
    return EPD_PANEL_WIDTH;
}

uint16_t epd_gfx_height(void)
{
    if (s_rotation == EPD_ROT_90 || s_rotation == EPD_ROT_270) {
        return EPD_PANEL_WIDTH;
    }
    return EPD_PANEL_HEIGHT;
}

uint8_t *epd_gfx_framebuffer(void)
{
    return s_framebuffer;
}

void epd_gfx_clear(uint8_t color)
{
    uint8_t value = (color == EPD_COLOR_BLACK) ? 0x00U : 0xFFU;

    for (uint32_t i = 0U; i < sizeof(s_framebuffer); i++) {
        if (s_framebuffer[i] != value) {
            memset(s_framebuffer, value, sizeof(s_framebuffer));
            s_dirty = 1U;
            return;
        }
    }
}

void epd_gfx_set_pixel(int16_t x, int16_t y, uint8_t color)
{
    int16_t nx;
    int16_t ny;
    uint32_t index;
    uint8_t mask;

    if (x < 0 || y < 0 || x >= (int16_t)epd_gfx_width() || y >= (int16_t)epd_gfx_height()) {
        return;
    }

    epd_gfx_to_native(x, y, &nx, &ny);
    index = (uint32_t)ny * EPD_BUFFER_WIDTH + ((uint32_t)nx >> 3);
    mask = (uint8_t)(0x80U >> (nx & 0x07));

    if (color != EPD_COLOR_BLACK) {
        if ((s_framebuffer[index] & mask) == 0U) {
            s_framebuffer[index] |= mask;
            s_dirty = 1U;
        }
    } else {
        if ((s_framebuffer[index] & mask) != 0U) {
            s_framebuffer[index] &= (uint8_t)~mask;
            s_dirty = 1U;
        }
    }
}

uint8_t epd_gfx_get_pixel(int16_t x, int16_t y)
{
    int16_t nx;
    int16_t ny;
    uint32_t index;
    uint8_t mask;

    if (x < 0 || y < 0 || x >= (int16_t)epd_gfx_width() || y >= (int16_t)epd_gfx_height()) {
        return EPD_COLOR_BLACK;
    }

    epd_gfx_to_native(x, y, &nx, &ny);
    index = (uint32_t)ny * EPD_BUFFER_WIDTH + ((uint32_t)nx >> 3);
    mask = (uint8_t)(0x80U >> (nx & 0x07));

    return (s_framebuffer[index] & mask) ? EPD_COLOR_WHITE : EPD_COLOR_BLACK;
}

void epd_gfx_hline(int16_t x, int16_t y, int16_t width, uint8_t color)
{
    for (int16_t i = 0; i < width; i++) {
        epd_gfx_set_pixel((int16_t)(x + i), y, color);
    }
}

void epd_gfx_vline(int16_t x, int16_t y, int16_t height, uint8_t color)
{
    for (int16_t i = 0; i < height; i++) {
        epd_gfx_set_pixel(x, (int16_t)(y + i), color);
    }
}

void epd_gfx_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t color)
{
    int16_t dx = (x1 > x0) ? (int16_t)(x1 - x0) : (int16_t)(x0 - x1);
    int16_t sx = (x0 < x1) ? 1 : -1;
    int16_t dy = (y1 > y0) ? (int16_t)(y0 - y1) : (int16_t)(y1 - y0);
    int16_t sy = (y0 < y1) ? 1 : -1;
    int16_t err = (int16_t)(dx + dy);

    for (;;) {
        epd_gfx_set_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) {
            break;
        }
        int16_t e2 = (int16_t)(err * 2);
        if (e2 >= dy) {
            err = (int16_t)(err + dy);
            x0 = (int16_t)(x0 + sx);
        }
        if (e2 <= dx) {
            err = (int16_t)(err + dx);
            y0 = (int16_t)(y0 + sy);
        }
    }
}

void epd_gfx_rect(int16_t x, int16_t y, int16_t width, int16_t height, uint8_t color)
{
    if (width <= 0 || height <= 0) {
        return;
    }

    epd_gfx_hline(x, y, width, color);
    epd_gfx_hline(x, (int16_t)(y + height - 1), width, color);
    epd_gfx_vline(x, y, height, color);
    epd_gfx_vline((int16_t)(x + width - 1), y, height, color);
}

void epd_gfx_fill_rect(int16_t x, int16_t y, int16_t width, int16_t height, uint8_t color)
{
    if (width <= 0 || height <= 0) {
        return;
    }

    for (int16_t j = 0; j < height; j++) {
        epd_gfx_hline(x, (int16_t)(y + j), width, color);
    }
}

void epd_gfx_bitmap(int16_t x, int16_t y, int16_t width, int16_t height, const uint8_t *bitmap, uint8_t fg, uint8_t bg)
{
    int16_t stride = (int16_t)((width + 7) / 8);

    for (int16_t row = 0; row < height; row++) {
        for (int16_t col = 0; col < width; col++) {
            uint8_t bit = (uint8_t)(0x80U >> (col & 0x07));
            uint8_t value = bitmap[row * stride + (col >> 3)];

            if ((value & bit) != 0U) {
                epd_gfx_set_pixel((int16_t)(x + col), (int16_t)(y + row), fg);
            } else if (bg != EPD_GFX_TRANSPARENT) {
                epd_gfx_set_pixel((int16_t)(x + col), (int16_t)(y + row), bg);
            }
        }
    }
}

void epd_gfx_char(int16_t x, int16_t y, char ch, uint8_t color, uint8_t bg, uint8_t scale)
{
    uint8_t glyph = (uint8_t)ch;

    if (scale == 0U) {
        return;
    }

    if (bg != EPD_GFX_TRANSPARENT) {
        epd_gfx_fill_rect(x, y, (int16_t)(EPD_GFX_CELL_WIDTH * scale), (int16_t)(EPD_GFX_CELL_HEIGHT * scale), bg);
    }

    for (uint8_t col = 0U; col < EPD_FONT_WIDTH; col++) {
        uint8_t bits = epd_font5x7[glyph * EPD_FONT_WIDTH + col];

        for (uint8_t row = 0U; row < EPD_FONT_HEIGHT; row++) {
            if ((bits & (uint8_t)(1U << row)) != 0U) {
                epd_gfx_fill_rect((int16_t)(x + (int16_t)col * scale), (int16_t)(y + (int16_t)row * scale), scale, scale, color);
            }
        }
    }
}

void epd_gfx_string(int16_t x, int16_t y, const char *text, uint8_t color, uint8_t bg, uint8_t scale)
{
    int16_t cursor_x = x;
    int16_t line_x = x;
    int16_t cursor_y = y;

    if (scale == 0U) {
        return;
    }

    for (const char *p = text; *p != '\0'; p++) {
        if (*p == '\n') {
            cursor_x = line_x;
            cursor_y = (int16_t)(cursor_y + EPD_GFX_CELL_HEIGHT * scale);
            continue;
        }

        epd_gfx_char(cursor_x, cursor_y, *p, color, bg, scale);
        cursor_x = (int16_t)(cursor_x + EPD_GFX_CELL_WIDTH * scale);
    }
}

/* Decode one UTF-8 sequence and advance *text.  Returns U+FFFD on bad input. */
static uint32_t utf8_next(const char **text)
{
    const uint8_t *s = (const uint8_t *)*text;
    uint32_t cp;
    uint8_t extra;

    if (s[0] < 0x80U) {
        *text += 1;
        return s[0];
    }
    if ((s[0] & 0xE0U) == 0xC0U) {
        cp = (uint32_t)(s[0] & 0x1FU);
        extra = 1U;
    } else if ((s[0] & 0xF0U) == 0xE0U) {
        cp = (uint32_t)(s[0] & 0x0FU);
        extra = 2U;
    } else if ((s[0] & 0xF8U) == 0xF0U) {
        cp = (uint32_t)(s[0] & 0x07U);
        extra = 3U;
    } else {
        *text += 1;
        return 0xFFFDU;
    }

    for (uint8_t i = 1U; i <= extra; i++) {
        if (s[i] == 0U || (s[i] & 0xC0U) != 0x80U) {
            *text += i;
            return 0xFFFDU;
        }
        cp = (cp << 6) | (uint32_t)(s[i] & 0x3FU);
    }

    *text += (1U + extra);
    return cp;
}

static void epd_gfx_cn_glyph(int16_t x, int16_t y, const uint8_t *glyph,
                             uint8_t color, uint8_t bg, uint8_t scale)
{
    for (uint8_t row = 0U; row < EPD_CNFONT_HEIGHT; row++) {
        for (uint8_t col = 0U; col < EPD_CNFONT_WIDTH; col++) {
            uint8_t bits = glyph[(uint16_t)row * EPD_CNFONT_STRIDE + (col >> 3)];
            uint8_t ink = (uint8_t)(bits & (uint8_t)(0x80U >> (col & 0x07)));
            int16_t px = (int16_t)(x + (int16_t)col * scale);
            int16_t py = (int16_t)(y + (int16_t)row * scale);

            if (ink != 0U) {
                epd_gfx_fill_rect(px, py, scale, scale, color);
            } else if (bg != EPD_GFX_TRANSPARENT) {
                epd_gfx_fill_rect(px, py, scale, scale, bg);
            }
        }
    }
}

int16_t epd_gfx_utf8_string(int16_t x, int16_t y, const char *text,
                            uint8_t color, uint8_t bg, uint8_t scale)
{
    int16_t cursor_x = x;

    if (scale == 0U || text == NULL) {
        return 0;
    }

    while (*text != '\0') {
        uint32_t cp = utf8_next(&text);

        if (cp == '\n') {
            /* Single-line API: treat a newline as a space-width gap. */
            cursor_x = (int16_t)(cursor_x + EPD_GFX_CELL_WIDTH * scale);
        } else if (cp < 0x80U) {
            epd_gfx_char(cursor_x, y, (char)cp, color, bg, scale);
            cursor_x = (int16_t)(cursor_x + EPD_GFX_CELL_WIDTH * scale);
        } else {
            const uint8_t *glyph = epd_cnfont_lookup(cp);

            if (glyph != NULL) {
                epd_gfx_cn_glyph(cursor_x, y, glyph, color, bg, scale);
            } else {
                epd_gfx_char(cursor_x, y, '?', color, bg, scale);
            }
            cursor_x = (int16_t)(cursor_x + EPD_CNFONT_WIDTH * scale);
        }
    }

    return (int16_t)(cursor_x - x);
}

int16_t epd_gfx_utf8_width(const char *text, uint8_t scale)
{
    int16_t width = 0;
    const char *p = text;

    if (text == NULL || scale == 0U) {
        return 0;
    }

    while (*p != '\0') {
        uint32_t cp = utf8_next(&p);

        width = (int16_t)(width + ((cp < 0x80U) ? EPD_GFX_CELL_WIDTH : EPD_CNFONT_WIDTH) * scale);
    }

    return width;
}

uint8_t epd_gfx_dirty(void)
{
    return s_dirty;
}

void epd_gfx_invalidate(void)
{
    s_dirty = 1U;
}

void epd_gfx_mark_flushed(void)
{
    s_dirty = 0U;
}

void epd_gfx_flush(void)
{
    epd_display(s_framebuffer);
    s_dirty = 0U;
}

void epd_gfx_flush_partial(void)
{
    epd_display_partial(s_framebuffer);
    s_dirty = 0U;
}

void epd_gfx_flush_base(void)
{
    epd_display_partial_base(s_framebuffer);
    s_dirty = 0U;
}