/**
 * @file  segfont.h
 * @brief 七段数码管字形：时钟页与倒计时页共用的数字绘制。
 *
 * 只支持数字与冒号；格子固定为 SEGFONT_WIDTH x SEGFONT_HEIGHT，
 * 冒号占 SEGFONT_COLON_WIDTH 宽。
 */
#ifndef SEGFONT_H
#define SEGFONT_H

#include <stdint.h>

#define SEGFONT_WIDTH 30
#define SEGFONT_HEIGHT 46
#define SEGFONT_GAP 4
#define SEGFONT_COLON_WIDTH 12

/* 整行推进宽度（含字间空隙，不含首字左侧留白）。 */
int16_t segfont_width(const char *text);

/* 字形在其格子内的左侧留白：「1」只有右侧两条竖段，留白最大；
 * 「3」「7」的横段端头稍缩进。用于按墨迹而不是格子居中。 */
int16_t segfont_ink_left(char ch, uint8_t thickness);

/* 从 (x, y) 开始画一行，y 为字形顶端。 */
void segfont_draw(int16_t x, int16_t y, const char *text, uint8_t thickness);

#endif /* SEGFONT_H */