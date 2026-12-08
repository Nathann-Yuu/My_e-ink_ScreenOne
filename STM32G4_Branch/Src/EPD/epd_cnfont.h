/**
 * @file  epd_cnfont.h
 * @brief 16x16 汉字子集（由 Tools/mkfont.py 生成）。
 *
 * 完整 GB2312 约 216 KB，超出 128 KB Flash，所以只烘焙用到的字。
 * 表按码点排序，查找用二分；ASCII 仍由 epd_gfx.c 的 5x7 字库处理。
 */
#ifndef EPD_CNFONT_H
#define EPD_CNFONT_H

#include <stdint.h>

#define EPD_CNFONT_WIDTH 16U
#define EPD_CNFONT_HEIGHT 16U
#define EPD_CNFONT_STRIDE 2U  /* 每行 2 字节 */

/* 已烘焙的汉字个数。 */
uint16_t epd_cnfont_count(void);

/* 查一个码点，返回 32 字节点阵（行优先、MSB first、1 = 墨点）；
 * 未烘焙的字符返回 NULL。 */
const uint8_t *epd_cnfont_lookup(uint32_t codepoint);

#endif /* EPD_CNFONT_H */