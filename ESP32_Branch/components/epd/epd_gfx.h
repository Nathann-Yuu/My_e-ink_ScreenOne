/**
 * @file  epd_gfx.h
 * @brief 单色图形层：framebuffer、旋转、基本图元与 UTF-8 文字。
 *
 * 坐标全部是逻辑坐标（默认 250x122 横向）；颜色约定 EPD_COLOR_BLACK=0、
 * EPD_COLOR_WHITE=1；EPD_GFX_TRANSPARENT 表示不画背景。
 * 所有绘图只改内存，不刷新面板。
 */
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
uint16_t epd_gfx_width(void);   /* 当前旋转下的逻辑宽 */
uint16_t epd_gfx_height(void);  /* 当前旋转下的逻辑高 */
uint8_t *epd_gfx_framebuffer(void);

/* 基本图元（越界像素自动裁剪）。 */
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

/* UTF-8 文字：ASCII 走 5x7 字库，其它码点查 16x16 汉字子集
 * （Tools/mkfont.py 生成，查不到画 '?'）。返回推进宽度（像素）。 */
int16_t epd_gfx_utf8_string(int16_t x, int16_t y, const char *text,
                            uint8_t color, uint8_t bg, uint8_t scale);
int16_t epd_gfx_utf8_width(const char *text, uint8_t scale);

/* 汉字与 ASCII 分开缩放：日期行数字用 ascii_scale=2 配 16 px 汉字。 */
int16_t epd_gfx_utf8_string_scaled(int16_t x, int16_t y, const char *text,
                                   uint8_t color, uint8_t bg,
                                   uint8_t ascii_scale, uint8_t cjk_scale);
int16_t epd_gfx_utf8_width_scaled(const char *text, uint8_t ascii_scale,
                                  uint8_t cjk_scale);

/* 刷新接口：flush=整屏（约 6.2 s），flush_partial=局部（约 0.52 s），
 * flush_base=建立局刷基准（双 bank + 整屏刷新）。 */
void epd_gfx_flush(void);
void epd_gfx_flush_partial(void);
/* 逻辑坐标窗口局刷：只重写窗口内 RAM（HS 档）；局刷波形仍扫全屏。 */
void epd_gfx_flush_partial_window(int16_t x, int16_t y, int16_t w, int16_t h);
void epd_gfx_flush_base(void);

/* 事务锁：时钟与 HTTP 推送分属不同任务，用 lock/unlock 包住一次
 * “绘制 + 刷新”，避免两边同时操作面板。 */
void epd_gfx_lock(void);
void epd_gfx_unlock(void);

/* 反转整个 framebuffer（不刷新）。 */
void epd_gfx_invert(void);

/* 自上次刷新以来 framebuffer 是否有实际变化。 */
uint8_t epd_gfx_dirty(void);

/* 强制下一次 flush 执行（例如诊断命令绕过 framebuffer 改过面板 RAM）。 */
void epd_gfx_invalidate(void);

/* 只清脏标记，不刷新（调用方已经用局部路径推过画面）。 */
void epd_gfx_mark_flushed(void);

#endif /* EPD_GFX_H */