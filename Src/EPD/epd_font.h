#ifndef EPD_FONT_H
#define EPD_FONT_H

#include <stdint.h>

#define EPD_FONT_WIDTH 5U
#define EPD_FONT_HEIGHT 8U /* 7-row glyph plus one descender row */
#define EPD_FONT_GLYPHS 256U

extern const uint8_t epd_font5x7[EPD_FONT_GLYPHS * EPD_FONT_WIDTH];

#endif /* EPD_FONT_H */