/**
 * @file  epd_gfx.c
 * @brief 单色图形层：framebuffer、逻辑坐标/旋转、基本图元与 UTF-8 文字。
 *
 * framebuffer 是面板原生方向的 1bpp 位图：250 行 x 16 字节（128 像素对齐，
 * 实际只用 122 像素），bit 1 = 白。所有绘图按逻辑坐标（默认 250x122 横向，
 * rot=90）进行，set_pixel 里换算成原生坐标。
 *
 * 脏标记 s_dirty 记录“自上次刷新以来是否有实际像素变化”，display_flush()
 * 据此跳过无变化的刷新。
 */
#include "epd_gfx.h"

#include <string.h>

#include "epd_cnfont.h"
#include "epd_font.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define EPD_GFX_CELL_WIDTH 6U  /* 5x7 字库含 1 列间距 */
#define EPD_GFX_CELL_HEIGHT 8U
/* ASCII 在 16 像素高的汉字行里垂直居中，避免与汉字基线错位。 */
#define EPD_GFX_ASCII_YOFF ((EPD_CNFONT_HEIGHT - EPD_GFX_CELL_HEIGHT) / 2U)

static uint8_t s_framebuffer[EPD_BUFFER_SIZE];
static epd_rotation_t s_rotation = EPD_ROT_90;
/* 只有像素真的改变时才置位；flush 成功后清零。 */
static uint8_t s_dirty = 1U;
static SemaphoreHandle_t s_lock;

/**
 * @brief 逻辑坐标 -> 面板原生坐标（考虑旋转）。
 *
 * rot=90 时逻辑 250x122 映射到原生 122x250：
 * nx = y, ny = 249 - x（画面顺时针旋转 90 度）。
 */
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

/**
 * @brief 初始化图形层：默认旋转 90 度，framebuffer 清成白色。
 */
void epd_gfx_init(void)
{
    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
    }
    s_rotation = EPD_ROT_90;
    epd_gfx_clear(EPD_COLOR_WHITE);
}

void epd_gfx_lock(void)
{
    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
}

void epd_gfx_unlock(void)
{
    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }
}

/**
 * @brief 设置逻辑旋转（0/90/180/270），只影响后续坐标换算，不重画已有内容。
 */
void epd_gfx_set_rotation(epd_rotation_t rotation)
{
    s_rotation = rotation;
}

/**
 * @brief 当前逻辑旋转。
 */
epd_rotation_t epd_gfx_rotation(void)
{
    return s_rotation;
}

/**
 * @brief 逻辑宽度（rot=90/270 时为 250，否则 122）。
 */
uint16_t epd_gfx_width(void)
{
    if (s_rotation == EPD_ROT_90 || s_rotation == EPD_ROT_270) {
        return EPD_PANEL_HEIGHT;
    }
    return EPD_PANEL_WIDTH;
}

/**
 * @brief 逻辑高度（rot=90/270 时为 122，否则 250）。
 */
uint16_t epd_gfx_height(void)
{
    if (s_rotation == EPD_ROT_90 || s_rotation == EPD_ROT_270) {
        return EPD_PANEL_WIDTH;
    }
    return EPD_PANEL_HEIGHT;
}

/**
 * @brief 暴露 framebuffer 指针（只读使用），供面板驱动直接写屏。
 */
uint8_t *epd_gfx_framebuffer(void)
{
    return s_framebuffer;
}

/**
 * @brief 用单色填满 framebuffer；内容本来就一致时不置脏标记。
 */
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

/**
 * @brief 写一个像素（逻辑坐标）；越界忽略，颜色未变化时不置脏标记。
 */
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

/**
 * @brief 读一个像素（逻辑坐标）；越界返回黑色。
 */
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

/**
 * @brief 画水平线：从 (x, y) 向右 width 像素。
 */
void epd_gfx_hline(int16_t x, int16_t y, int16_t width, uint8_t color)
{
    for (int16_t i = 0; i < width; i++) {
        epd_gfx_set_pixel((int16_t)(x + i), y, color);
    }
}

/**
 * @brief 画垂直线：从 (x, y) 向下 height 像素。
 */
void epd_gfx_vline(int16_t x, int16_t y, int16_t height, uint8_t color)
{
    for (int16_t i = 0; i < height; i++) {
        epd_gfx_set_pixel(x, (int16_t)(y + i), color);
    }
}

/**
 * @brief 画任意直线（整数 Bresenham，无浮点）。
 */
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

/**
 * @brief 画空心矩形（四条边）。
 */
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

/**
 * @brief 画实心矩形（逐行水平线填充）。
 */
void epd_gfx_fill_rect(int16_t x, int16_t y, int16_t width, int16_t height, uint8_t color)
{
    if (width <= 0 || height <= 0) {
        return;
    }

    for (int16_t j = 0; j < height; j++) {
        epd_gfx_hline(x, (int16_t)(y + j), width, color);
    }
}

/**
 * @brief 画 1bpp 位图：行优先、MSB first，位 1 用 fg，位 0 用 bg。
 *
 * bg 传 EPD_GFX_TRANSPARENT 时位 0 不画（保留背景）。
 */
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

/**
 * @brief 画一个 5x7 ASCII 字符，按 scale 放大。
 *
 * 字库按列存储，每列低 7 位是自上而下的像素（1 = 墨点）。
 * bg 非透明时先铺底色；否则只画前景像素。
 */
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

/**
 * @brief 画一行 ASCII 字符串（'\n' 换行到下一行行首）。
 *
 * 字宽固定 6*scale 像素（5 像素字形 + 1 像素间距）。
 */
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

/**
 * @brief 解码一个 UTF-8 序列并前移 *text；非法字节返回 U+FFFD。
 *
 * 支持 1..4 字节序列，不校验码点范围（字库查不到会画 '?'）。
 */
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

/**
 * @brief 画一个 16x16 汉字字形（行优先、MSB first，1 = 墨点）。
 *
 * @param glyph 32 字节的点阵数据，由 epd_cnfont_lookup() 给出
 */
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

/**
 * @brief 画 UTF-8 字符串：ASCII 用 5x7，汉字用内置 16x16 子集。
 *
 * 子集里没有的汉字画 '?'。返回整串的推进宽度（像素），便于居中排版。
 */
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
            epd_gfx_char(cursor_x, (int16_t)(y + EPD_GFX_ASCII_YOFF * scale),
                         (char)cp, color, bg, scale);
            cursor_x = (int16_t)(cursor_x + EPD_GFX_CELL_WIDTH * scale);
        } else {
            const uint8_t *glyph = epd_cnfont_lookup(cp);

            if (glyph != NULL) {
                epd_gfx_cn_glyph(cursor_x, y, glyph, color, bg, scale);
            } else {
                epd_gfx_char(cursor_x, (int16_t)(y + EPD_GFX_ASCII_YOFF * scale),
                             '?', color, bg, scale);
            }
            cursor_x = (int16_t)(cursor_x + EPD_CNFONT_WIDTH * scale);
        }
    }

    return (int16_t)(cursor_x - x);
}

/**
 * @brief 计算 UTF-8 字符串的绘制宽度（像素），不画。
 */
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

/**
 * @brief 汉字与 ASCII 使用不同缩放的 UTF-8 绘制。
 *
 * 日期行里阿拉伯数字用 scale 2（约 14 px 高）配 16 px 汉字，
 * 避免数字明显小于“年月日”等汉字。
 */
int16_t epd_gfx_utf8_string_scaled(int16_t x, int16_t y, const char *text,
                                   uint8_t color, uint8_t bg,
                                   uint8_t ascii_scale, uint8_t cjk_scale)
{
    int16_t cursor_x = x;
    int16_t ascii_yoff;

    if (ascii_scale == 0U || cjk_scale == 0U || text == NULL) {
        return 0;
    }

    /* ASCII 字形实际是 7 行（EPD_FONT_HEIGHT 含 1 行下伸空间），
     * 按汉字行的高度垂直居中。 */
    ascii_yoff = (int16_t)((EPD_CNFONT_HEIGHT * cjk_scale -
                            (EPD_FONT_HEIGHT - 1U) * ascii_scale) / 2);

    while (*text != '\0') {
        uint32_t cp = utf8_next(&text);

        if (cp == '\n') {
            cursor_x = (int16_t)(cursor_x + EPD_GFX_CELL_WIDTH * cjk_scale);
        } else if (cp < 0x80U) {
            epd_gfx_char(cursor_x, (int16_t)(y + ascii_yoff), (char)cp,
                         color, bg, ascii_scale);
            cursor_x = (int16_t)(cursor_x +
                                 EPD_GFX_CELL_WIDTH * ascii_scale);
        } else {
            const uint8_t *glyph = epd_cnfont_lookup(cp);

            if (glyph != NULL) {
                epd_gfx_cn_glyph(cursor_x, y, glyph, color, bg, cjk_scale);
            } else {
                epd_gfx_char(cursor_x, (int16_t)(y + ascii_yoff), '?',
                             color, bg, ascii_scale);
            }
            cursor_x = (int16_t)(cursor_x + EPD_CNFONT_WIDTH * cjk_scale);
        }
    }

    return (int16_t)(cursor_x - x);
}

/**
 * @brief 计算混合缩放字符串的绘制宽度，不画。
 */
int16_t epd_gfx_utf8_width_scaled(const char *text, uint8_t ascii_scale,
                                  uint8_t cjk_scale)
{
    int16_t width = 0;
    const char *p = text;

    if (text == NULL || ascii_scale == 0U || cjk_scale == 0U) {
        return 0;
    }

    while (*p != '\0') {
        uint32_t cp = utf8_next(&p);

        width = (int16_t)(width +
                          ((cp < 0x80U)
                               ? EPD_GFX_CELL_WIDTH * ascii_scale
                               : EPD_CNFONT_WIDTH * cjk_scale));
    }

    return width;
}

/**
 * @brief 反转整个 framebuffer（不刷新）。
 */
void epd_gfx_invert(void)
{
    for (uint32_t i = 0U; i < sizeof(s_framebuffer); i++) {
        s_framebuffer[i] = (uint8_t)~s_framebuffer[i];
    }
    s_dirty = 1U;
}

/**
 * @brief 自上次刷新以来 framebuffer 是否变化过。
 */
uint8_t epd_gfx_dirty(void)
{
    return s_dirty;
}

/**
 * @brief 强制下一次 flush 执行（例如诊断命令直接改过面板 RAM）。
 */
void epd_gfx_invalidate(void)
{
    s_dirty = 1U;
}

/**
 * @brief 仅清除脏标记（调用方已经通过局部刷新推过画面）。
 */
void epd_gfx_mark_flushed(void)
{
    s_dirty = 0U;
}

/**
 * @brief 整屏刷新：把 framebuffer 写进面板并清除脏标记（阻塞约 6.2 s）。
 */
void epd_gfx_flush(void)
{
    epd_display(s_framebuffer);
    s_dirty = 0U;
}

/**
 * @brief 局部刷新（HS 档使用局部 LUT，约 0.52 s/帧）。
 */
void epd_gfx_flush_partial(void)
{
    epd_display_partial(s_framebuffer);
    s_dirty = 0U;
}

/**
 * @brief 逻辑坐标窗口局刷。
 *
 * 把逻辑矩形换算到面板原生坐标后交给 epd_display_partial_window()；
 * 非 HS 档由面板驱动退回整屏局刷。
 */
void epd_gfx_flush_partial_window(int16_t x, int16_t y, int16_t w, int16_t h)
{
    int16_t nx0;
    int16_t ny0;
    int16_t nx1;
    int16_t ny1;

    if (w <= 0 || h <= 0) {
        return;
    }
    epd_gfx_to_native(x, y, &nx0, &ny0);
    epd_gfx_to_native((int16_t)(x + w - 1), (int16_t)(y + h - 1), &nx1, &ny1);
    if (nx0 > nx1) {
        int16_t t = nx0;
        nx0 = nx1;
        nx1 = t;
    }
    if (ny0 > ny1) {
        int16_t t = ny0;
        ny0 = ny1;
        ny1 = t;
    }
    epd_display_partial_window(s_framebuffer, (uint16_t)nx0, (uint16_t)ny0,
                               (uint16_t)(nx1 - nx0 + 1),
                               (uint16_t)(ny1 - ny0 + 1));
    s_dirty = 0U;
}

/**
 * @brief 写两遍 RAM bank 并整屏刷新，建立局部刷新基准。
 */
void epd_gfx_flush_base(void)
{
    epd_display_partial_base(s_framebuffer);
    s_dirty = 0U;
}