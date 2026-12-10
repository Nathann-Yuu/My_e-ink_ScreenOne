/**
 * @file  countdown.h
 * @brief 下班倒计时页：手提箱图标 + 大号倒计时，目标时间与显示方式由网页设置。
 *
 * 显示方式保存在 NVS：只显示时钟、只显示倒计时，或两者按固定间隔循环。
 * 倒计时每秒局部刷新；下班后改为显示已下班/加班时长，次日 0 点重新计时。
 */
#ifndef COUNTDOWN_H
#define COUNTDOWN_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef enum {
    DISPLAY_CLOCK = 0,     /* 只显示时钟页 */
    DISPLAY_COUNTDOWN = 1, /* 只显示倒计时页 */
    DISPLAY_CYCLE = 2,     /* 时钟与倒计时轮流显示 */
    DISPLAY_MODE_COUNT,
} display_mode_t;

typedef struct {
    uint8_t hour;       /* 下班小时 0-23 */
    uint8_t minute;     /* 下班分钟 0-59 */
    display_mode_t mode;
    uint16_t cycle_sec; /* 循环模式每页停留秒数 */
    bool show_seconds;  /* 倒计时显示到秒；关闭时每分钟才刷新一次 */
} countdown_config_t;

/* 当前配置（首次调用从 NVS 载入；缺失时用 18:00、只显示时钟）。 */
countdown_config_t countdown_config(void);
/* 校验并保存配置；非法参数返回 ESP_ERR_INVALID_ARG。 */
esp_err_t countdown_config_save(const countdown_config_t *cfg);
const char *countdown_mode_name(display_mode_t mode);

/* 画倒计时页并建立局刷基准（整屏刷新约 6.2 s）。时间未对时直接返回。 */
void countdown_start(void);
/* 每秒推进一次；跨分钟、跨下班点或首字变化时改用整屏刷新。 */
void countdown_poll(void);
bool countdown_running(void);
void countdown_stop(void);

#endif /* COUNTDOWN_H */