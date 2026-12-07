#include "display.h"

#include <string.h>

#include "bsp_system.h"
#include "epd_gfx.h"

/* Widest logical image: (250 + 7) / 8 = 32 bytes per row. */
#define DISPLAY_MAX_STRIDE 32U

typedef struct {
    uint8_t active;
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
    uint8_t fg;
    uint8_t bg;
    uint8_t stride;
    uint16_t row;
    uint8_t col;
    uint8_t row_buf[DISPLAY_MAX_STRIDE];
    uint32_t total;
    uint32_t received;
    uint32_t crc;
} display_image_t;

static display_image_t s_img;

/* What the panel currently shows, written to the controller's reference bank
 * before each partial update.  The controller cannot be read back, so this
 * shadow copy is the only way to do deterministic partial refreshes. */
static uint8_t s_prev[EPD_BUFFER_SIZE];
static uint8_t s_prev_valid;

const char *display_status_str(display_status_t status)
{
    switch (status) {
    case DISPLAY_OK:
        return "ok";
    case DISPLAY_UNCHANGED:
        return "unchanged";
    case DISPLAY_ERR_PARAM:
        return "bad parameter";
    case DISPLAY_ERR_STATE:
        return "no active transfer";
    case DISPLAY_ERR_OVERFLOW:
        return "payload overflow";
    case DISPLAY_ERR_INCOMPLETE:
        return "payload incomplete";
    case DISPLAY_ERR_NO_BASELINE:
        return "no partial baseline, run pbase first";
    default:
        return "error";
    }
}

static uint32_t crc32_byte(uint32_t crc, uint8_t byte)
{
    crc ^= byte;
    for (uint8_t i = 0U; i < 8U; i++) {
        crc = (crc >> 1) ^ (0xEDB88320U & (0U - (crc & 1U)));
    }
    return crc;
}

void display_init(void)
{
    memset(&s_img, 0, sizeof(s_img));
    epd_gfx_init();
}

uint8_t display_dirty(void)
{
    return epd_gfx_dirty();
}

display_status_t display_clear(uint8_t color)
{
    epd_gfx_clear(color);
    return DISPLAY_OK;
}

display_status_t display_text(int16_t x, int16_t y, uint8_t scale, const char *text)
{
    if (text == NULL || scale == 0U || scale > 8U) {
        return DISPLAY_ERR_PARAM;
    }

    epd_gfx_utf8_string(x, y, text, EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, scale);
    return DISPLAY_OK;
}

display_status_t display_rect(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t fill)
{
    if (w <= 0 || h <= 0) {
        return DISPLAY_ERR_PARAM;
    }

    if (fill != 0U) {
        epd_gfx_fill_rect(x, y, w, h, EPD_COLOR_BLACK);
    } else {
        epd_gfx_rect(x, y, w, h, EPD_COLOR_BLACK);
    }
    return DISPLAY_OK;
}

display_status_t display_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t color)
{
    epd_gfx_line(x0, y0, x1, y1, color);
    return DISPLAY_OK;
}

void display_image_abort(void)
{
    s_img.active = 0U;
}

uint8_t display_image_active(void)
{
    return s_img.active;
}

uint32_t display_image_total(void)
{
    return s_img.total;
}

uint32_t display_image_received(void)
{
    return s_img.received;
}

uint32_t display_image_crc(void)
{
    return s_img.crc ^ 0xFFFFFFFFU;
}

display_status_t display_image_begin(int16_t x, int16_t y, int16_t w, int16_t h,
                                     uint8_t fg, uint8_t bg)
{
    uint32_t stride;

    if (s_img.active != 0U) {
        return DISPLAY_ERR_STATE;
    }
    if (w <= 0 || h <= 0 || w > (int16_t)EPD_PANEL_HEIGHT || h > (int16_t)EPD_PANEL_HEIGHT) {
        return DISPLAY_ERR_PARAM;
    }

    stride = ((uint32_t)w + 7U) / 8U;
    if (stride == 0U || stride > DISPLAY_MAX_STRIDE) {
        return DISPLAY_ERR_PARAM;
    }

    memset(&s_img, 0, sizeof(s_img));
    s_img.x = x;
    s_img.y = y;
    s_img.w = w;
    s_img.h = h;
    s_img.fg = (fg != 0U) ? 1U : 0U;
    s_img.bg = (bg != 0U) ? 1U : 0U;
    s_img.stride = (uint8_t)stride;
    s_img.total = stride * (uint32_t)h;
    s_img.received = 0U;
    s_img.crc = 0xFFFFFFFFU;
    s_img.active = 1U;
    return DISPLAY_OK;
}

/* One complete source row is in row_buf; expand it into the framebuffer. */
static void display_blit_row(void)
{
    int16_t py = (int16_t)(s_img.y + (int16_t)s_img.row);

    for (int16_t col = 0; col < s_img.w; col++) {
        uint8_t bit = (uint8_t)(0x80U >> (col & 0x07));

        if ((s_img.row_buf[(uint16_t)col >> 3] & bit) != 0U) {
            epd_gfx_set_pixel((int16_t)(s_img.x + col), py, s_img.fg);
        } else {
            epd_gfx_set_pixel((int16_t)(s_img.x + col), py, s_img.bg);
        }
    }
}

display_status_t display_image_data(const uint8_t *data, uint32_t length)
{
    if (s_img.active == 0U) {
        return DISPLAY_ERR_STATE;
    }
    if (data == NULL && length > 0U) {
        return DISPLAY_ERR_PARAM;
    }
    if ((s_img.received + length) > s_img.total) {
        return DISPLAY_ERR_OVERFLOW;
    }

    for (uint32_t i = 0U; i < length; i++) {
        s_img.row_buf[s_img.col] = data[i];
        s_img.crc = crc32_byte(s_img.crc, data[i]);
        s_img.received++;
        s_img.col++;

        if (s_img.col >= s_img.stride) {
            display_blit_row();
            s_img.row++;
            s_img.col = 0U;
        }
    }
    return DISPLAY_OK;
}

display_status_t display_image_end(void)
{
    if (s_img.active == 0U) {
        return DISPLAY_ERR_STATE;
    }
    if (s_img.received != s_img.total) {
        return DISPLAY_ERR_INCOMPLETE;
    }

    s_img.active = 0U;
    return DISPLAY_OK;
}

display_status_t display_flush(uint32_t *elapsed_ms)
{
    uint32_t start;

    if (epd_gfx_dirty() == 0U) {
        if (elapsed_ms != NULL) {
            *elapsed_ms = 0U;
        }
        return DISPLAY_UNCHANGED;
    }

    start = bsp_millis();
    epd_gfx_flush();
    s_prev_valid = 0U; /* 0x26 is not written by a full update */
    if (elapsed_ms != NULL) {
        *elapsed_ms = bsp_millis() - start;
    }
    return DISPLAY_OK;
}

display_status_t display_baseline(uint32_t *elapsed_ms)
{
    uint32_t start = bsp_millis();

    epd_gfx_flush_base();
    memcpy(s_prev, epd_gfx_framebuffer(), EPD_BUFFER_SIZE);
    s_prev_valid = 1U;
    if (elapsed_ms != NULL) {
        *elapsed_ms = bsp_millis() - start;
    }
    return DISPLAY_OK;
}

display_status_t display_flush_partial(uint32_t *elapsed_ms)
{
    uint32_t start;

    if (s_prev_valid == 0U) {
        return DISPLAY_ERR_NO_BASELINE;
    }
    if (epd_gfx_dirty() == 0U) {
        if (elapsed_ms != NULL) {
            *elapsed_ms = 0U;
        }
        return DISPLAY_UNCHANGED;
    }

    start = bsp_millis();
    epd_display_partial_pair(epd_gfx_framebuffer(), s_prev);
    memcpy(s_prev, epd_gfx_framebuffer(), EPD_BUFFER_SIZE);
    epd_gfx_mark_flushed();
    if (elapsed_ms != NULL) {
        *elapsed_ms = bsp_millis() - start;
    }
    return DISPLAY_OK;
}