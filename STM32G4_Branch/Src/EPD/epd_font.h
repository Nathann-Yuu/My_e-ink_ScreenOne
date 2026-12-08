/**
 * @file  epd_font.h
 * @brief 5x7 ASCII 字库（Adafruit glcdfont 派生，BSD）。
 *
 * 每字符 5 列，每列 1 字节：bit0 = 最上面一行，bit7 用于下伸部分。
 * epd_font5x7[c * EPD_FONT_WIDTH + col] 即字符 c 第 col 列的点阵。
 */
#ifndef EPD_FONT_H
#define EPD_FONT_H

#include <stdint.h>

#define EPD_FONT_WIDTH 5U
#define EPD_FONT_HEIGHT 8U /* 7 行字形 + 1 行下伸空间 */
#define EPD_FONT_GLYPHS 256U

extern const uint8_t epd_font5x7[EPD_FONT_GLYPHS * EPD_FONT_WIDTH];

#endif /* EPD_FONT_H */