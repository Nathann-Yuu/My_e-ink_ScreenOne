/**
 * @file  segfont.c
 * @brief 七段数码管字形：段表、斜切端头与墨迹留白。
 */
#include "segfont.h"

#include "epd.h"
#include "epd_gfx.h"

/* bit0=A 上、1=B 右上、2=C 右下、3=D 下、4=E 左下、5=F 左上、6=G 中。 */
static const uint8_t s_seg_map[10] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F,
};

int16_t segfont_width(const char *text)
{
    int16_t width = 0;
    int count = 0;

    for (const char *p = text; *p != '\0'; p++) {
        width = (int16_t)(width +
                          ((*p == ':') ? SEGFONT_COLON_WIDTH : SEGFONT_WIDTH));
        count++;
    }
    if (count > 1) {
        width = (int16_t)(width + (count - 1) * SEGFONT_GAP);
    }
    return width;
}

int16_t segfont_ink_left(char ch, uint8_t thickness)
{
    if (ch == '1') {
        return (int16_t)(SEGFONT_WIDTH - 1 - thickness);
    }
    if (ch == '3' || ch == '7') {
        return (int16_t)(thickness / 2);
    }
    return 0;
}

/* 一条横段：两端沿 45° 收窄，模拟数码管笔画的斜切端头。 */
static void seg_h(int16_t left, int16_t center_y, int16_t right,
                  uint8_t thickness)
{
    int16_t half = (int16_t)(thickness / 2);

    for (int16_t d = -half; d <= half; d++) {
        int16_t inset = (d < 0) ? (int16_t)-d : d;
        int16_t x0 = (int16_t)(left + inset);
        int16_t x1 = (int16_t)(right - inset);

        if (x1 >= x0) {
            epd_gfx_hline(x0, (int16_t)(center_y + d),
                          (int16_t)(x1 - x0 + 1), EPD_COLOR_BLACK);
        }
    }
}

/* 一条竖段：上下两端同样 45° 收窄。 */
static void seg_v(int16_t center_x, int16_t top, int16_t bottom,
                  uint8_t thickness)
{
    int16_t half = (int16_t)(thickness / 2);

    for (int16_t d = -half; d <= half; d++) {
        int16_t inset = (d < 0) ? (int16_t)-d : d;
        int16_t y0 = (int16_t)(top + inset);
        int16_t y1 = (int16_t)(bottom - inset);

        if (y1 >= y0) {
            epd_gfx_vline((int16_t)(center_x + d), y0,
                          (int16_t)(y1 - y0 + 1), EPD_COLOR_BLACK);
        }
    }
}

void segfont_draw(int16_t x, int16_t y, const char *text, uint8_t thickness)
{
    int16_t cx = x;
    int16_t half = SEGFONT_HEIGHT / 2;
    int16_t xa = (int16_t)(thickness / 2);
    int16_t xb = (int16_t)(SEGFONT_WIDTH - 1 - thickness / 2);
    int16_t yt = (int16_t)(thickness / 2);
    int16_t ym = (int16_t)half;
    int16_t yb = (int16_t)(SEGFONT_HEIGHT - 1 - thickness / 2);

    for (const char *p = text; *p != '\0'; p++) {
        if (*p == ':') {
            int16_t dx = (int16_t)(cx +
                                   (SEGFONT_COLON_WIDTH - thickness) / 2);

            epd_gfx_fill_rect(dx, (int16_t)(y + 13), thickness, thickness,
                              EPD_COLOR_BLACK);
            epd_gfx_fill_rect(dx,
                              (int16_t)(y + SEGFONT_HEIGHT - 13 - thickness),
                              thickness, thickness, EPD_COLOR_BLACK);
            cx = (int16_t)(cx + SEGFONT_COLON_WIDTH + SEGFONT_GAP);
            continue;
        }
        if (*p < '0' || *p > '9') {
            cx = (int16_t)(cx + SEGFONT_WIDTH + SEGFONT_GAP);
            continue;
        }

        uint8_t seg = s_seg_map[*p - '0'];

        if (seg & 0x01) { /* A */
            seg_h((int16_t)(cx + xa), (int16_t)(y + yt),
                  (int16_t)(cx + xb), thickness);
        }
        if (seg & 0x02) { /* B */
            seg_v((int16_t)(cx + xb), (int16_t)(y + yt),
                  (int16_t)(y + ym - thickness / 2), thickness);
        }
        if (seg & 0x04) { /* C */
            seg_v((int16_t)(cx + xb), (int16_t)(y + ym + thickness / 2),
                  (int16_t)(y + yb), thickness);
        }
        if (seg & 0x08) { /* D */
            seg_h((int16_t)(cx + xa), (int16_t)(y + yb),
                  (int16_t)(cx + xb), thickness);
        }
        if (seg & 0x10) { /* E */
            seg_v((int16_t)(cx + xa), (int16_t)(y + ym + thickness / 2),
                  (int16_t)(y + yb), thickness);
        }
        if (seg & 0x20) { /* F */
            seg_v((int16_t)(cx + xa), (int16_t)(y + yt),
                  (int16_t)(y + ym - thickness / 2), thickness);
        }
        if (seg & 0x40) { /* G */
            seg_h((int16_t)(cx + xa), (int16_t)(y + ym),
                  (int16_t)(cx + xb), thickness);
        }
        cx = (int16_t)(cx + SEGFONT_WIDTH + SEGFONT_GAP);
    }
}