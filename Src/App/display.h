/**
 * @file  display.h
 * @brief 应用层显示接口：绘图、1bpp 图像流式上传与刷新控制。
 *
 * 绘图调用只改内存里的 framebuffer，不会立刻刷屏；display_flush() 才把
 * 整帧推到面板（本屏一次约 6.2 s）。因此一批元素只付一次波形代价，
 * 内容没变时 flush 会直接跳过。
 *
 * 坐标是逻辑坐标（受旋转影响），超出屏幕的像素自动裁掉。
 */
#ifndef DISPLAY_H
#define DISPLAY_H

#include <stdint.h>

#include "epd.h"

typedef enum {
    DISPLAY_OK = 0,
    DISPLAY_UNCHANGED,     /* flush: framebuffer matches what the panel shows */
    DISPLAY_ERR_PARAM,     /* bad coordinates, size, scale or hex input       */
    DISPLAY_ERR_STATE,     /* image command outside an active transfer        */
    DISPLAY_ERR_OVERFLOW,  /* more payload bytes than the transfer announced  */
    DISPLAY_ERR_INCOMPLETE,/* 'end' before all payload bytes arrived          */
    DISPLAY_ERR_NO_BASELINE,/* partial refresh before display_baseline()      */
} display_status_t;

const char *display_status_str(display_status_t status);

void display_init(void);

/* Drawing.  Coordinates are logical (rotation applies); out-of-range pixels
 * are clipped. */
display_status_t display_clear(uint8_t color);
display_status_t display_text(int16_t x, int16_t y, uint8_t scale, const char *text);
display_status_t display_rect(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t fill);
display_status_t display_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t color);

/* Streaming 1-bpp image upload.
 *
 * Payload layout: row-major, MSB first, row stride = (w + 7) / 8 bytes, total
 * = stride * h bytes.  A 1 bit selects `fg`, a 0 bit selects `bg`.
 * Call begin, then data one or more times, then end.  Nothing is drawn on the
 * panel until "end" (the caller then flushes). */
display_status_t display_image_begin(int16_t x, int16_t y, int16_t w, int16_t h,
                                     uint8_t fg, uint8_t bg);
display_status_t display_image_data(const uint8_t *data, uint32_t length);
display_status_t display_image_end(void);
void display_image_abort(void);

uint8_t display_image_active(void);
uint32_t display_image_total(void);
uint32_t display_image_received(void);
uint32_t display_image_crc(void);   /* CRC-32 of what has arrived so far */

/* Push the framebuffer to the panel.  Returns DISPLAY_UNCHANGED and skips the
 * ~6 s refresh when nothing has changed since the last flush. */
display_status_t display_flush(uint32_t *elapsed_ms);

/* 局部刷新路径（HS 档已于 2026-12-07 验证，单帧约 0.52 s）。
 *
 * display_baseline() 把当前帧写进两个 RAM bank 并整屏刷新一次，作为参照；
 * 之后 display_flush_partial() 只写新帧，控制器用局部波形更新像素。
 * 任何整屏刷新后 s_prev 失效，若局刷结果异常，先重做 baseline。 */
display_status_t display_baseline(uint32_t *elapsed_ms);
display_status_t display_flush_partial(uint32_t *elapsed_ms);

uint8_t display_dirty(void);

#endif /* DISPLAY_H */