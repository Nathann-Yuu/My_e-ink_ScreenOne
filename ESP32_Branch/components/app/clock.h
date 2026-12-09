/**
 * @file  clock.h
 * @brief 时钟页：整页 baseline 后按秒局部刷新，每 10 分钟全刷清残影。
 */
#ifndef CLOCK_H
#define CLOCK_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef enum {
    CLOCK_FONT_CLASSIC = 0,   /* 5x7 像素放大（原有样式） */
    CLOCK_FONT_SEGMENT,       /* 七段数码管，粗笔画 */
    CLOCK_FONT_SEGMENT_THIN,  /* 七段数码管，细笔画 */
    CLOCK_FONT_COUNT,
} clock_font_t;

/* 画当前时间并做 baseline 全刷（约 6.2 s），之后由 clock_poll() 推进。 */
void clock_start(void);
/* 强制重画当前时间并重建基准（用于从手动推送画面返回时钟）。 */
void clock_refresh(void);
/* 每秒最多推进一次；到全刷间隔时改用 baseline。 */
void clock_poll(void);
bool clock_running(void);
/* 停止时钟推进；屏幕保持最后一幅画面。 */
void clock_stop(void);

/* 时钟数字字体：设置会写入 NVS；若时钟正在运行立即重绘并全刷。 */
clock_font_t clock_font(void);
const char *clock_font_name(clock_font_t font);
esp_err_t clock_set_font(clock_font_t font);

/* 已完成的秒刷新次数（诊断）。 */
uint32_t clock_ticks(void);

#endif /* CLOCK_H */