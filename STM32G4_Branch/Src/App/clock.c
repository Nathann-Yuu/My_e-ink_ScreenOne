/**
 * @file  clock.c
 * @brief 时钟页：秒级刷新（局部刷新），每分钟整点做一次全刷清理残影。
 *
 * 局刷原理（来自 reiyawea/HanshowClock，2026-12-07 本机验证通过）：
 * 面板不能用 0x22=0xFF 选局刷；要把一张 29 字节局部 LUT 写进 0x32，
 * 然后仍用 0xC7/0x20 触发（见 Src/EPD/epd.c 的 s_lut_hs_partial）。
 * 一帧局部更新实测约 0.5 s，足以做 1 Hz 秒刷新。
 *
 * 时序：
 * - clock_start()：画整页并建立 baseline（全刷约 6.5 s），two RAM banks
 *   都写入同一帧，作为后续局部更新的参照；
 * - clock_poll()：每秒重画并 display_flush_partial()；
 * - 每分钟把内容水平偏移 1 像素（-1/0/+1 循环），分散长期局刷的磨损；
 * - 每 10 分钟做一次 baseline 全刷，清掉积累的残影（参考驱动是整点全刷，
 *   这里缩短间隔以便在桌面上看清）。
 *
 * 时间基准：start 时由主机给出 HH:MM:SS，之后用 bsp_millis() 累加；
 * 板上没有 RTC 电池，断电后需要主机重新下发时间。
 */
#include "clock.h"

#include <stdio.h>

#include "bsp_system.h"
#include "display.h"
#include "epd_gfx.h"

/* 内容水平偏移周期：每分钟移动 1 像素，3 分钟后回到原位。 */
#define CLOCK_SHIFT_PERIOD 3U
/* 局刷之间插入全刷的间隔（秒）。 */
#define CLOCK_FULL_REFRESH_SEC (10U * 60U)

static uint8_t s_running;        /* 1 = 时钟正在运行 */
static uint32_t s_base_ms;       /* clock_start() 时刻的毫秒时基 */
static uint32_t s_base_sec;      /* clock_start() 时刻的当天秒数 */
static uint32_t s_last_sec;      /* 上次绘制对应的“当天第几秒” */
static uint32_t s_last_full_sec; /* 上次全刷对应的当天秒数 */
static uint32_t s_ticks;         /* 已完成的秒刷新次数（诊断用） */
static uint32_t s_last_flush_ms; /* 最近一次刷新耗时（毫秒） */

/**
 * @brief 把当天秒数画成时钟页（只改 framebuffer，不刷新）。
 *
 * 页面布局：外框；左上「电子钟」；右上 "2.13 INCH"；
 * 中间 HH:MM:SS（5x7 字库放大 5 倍，水平居中）；下方细分隔线与底部署名。
 * 除边框外，所有内容按分钟做 -1/0/+1 像素的横向偏移，用来分散局刷磨损。
 *
 * @param sec 当天 0..86399 秒
 */
static void clock_draw(uint32_t sec)
{
    int hh = (int)((sec / 3600U) % 24U);
    int mm = (int)((sec / 60U) % 60U);
    int ss = (int)(sec % 60U);
    int16_t w = (int16_t)epd_gfx_width();
    int16_t h = (int16_t)epd_gfx_height();
    int16_t shift = (int16_t)((sec / 60U) % CLOCK_SHIFT_PERIOD) - 1;
    char text[10];
    int16_t text_w;

    epd_gfx_clear(EPD_COLOR_WHITE);
    epd_gfx_rect(0, 0, w, h, EPD_COLOR_BLACK); /* 边框固定，不参与偏移 */

    epd_gfx_utf8_string((int16_t)(8 + shift), 6, "电子钟",
                        EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string((int16_t)(w - 8 - 9 * 6 + shift), 10, "2.13 INCH",
                   EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);

    /* HH:MM:SS = 8 个 6 像素宽的字符，放大 5 倍 = 240 像素，居中 */
    snprintf(text, sizeof(text), "%02d:%02d:%02d", hh, mm, ss);
    text_w = epd_gfx_utf8_width(text, 5);
    epd_gfx_utf8_string((int16_t)((w - text_w) / 2 + shift), 40, text,
                        EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 5);

    /* 时间下方的细线：给页面一点结构 */
    epd_gfx_hline((int16_t)(20 + shift), 96, (int16_t)(w - 40), EPD_COLOR_BLACK);
    epd_gfx_string((int16_t)(20 + shift), 102, "HANS HOW  E-INK",
                   EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
}

/**
 * @brief 启动时钟：画整页并整屏刷新，建立局刷 baseline。
 *
 * @param hh 小时 0..23（超出按 24 取模）
 * @param mm 分钟 0..59（超出按 60 取模）
 * @param ss 秒 0..59（超出按 60 取模）
 *
 * 该函数内部阻塞约 6.5 s（一次 baseline 全刷）。
 */
void clock_start(int hh, int mm, int ss)
{
    uint32_t sec = (uint32_t)((hh % 24) * 3600 + (mm % 60) * 60 + (ss % 60));

    s_base_sec = sec % 86400U;
    s_base_ms = bsp_millis();
    s_last_sec = s_base_sec;
    s_last_full_sec = s_base_sec;
    s_ticks = 0U;
    s_last_flush_ms = 0U;

    clock_draw(s_base_sec);
    (void)display_baseline(&s_last_flush_ms);
    s_running = 1U;
}

/**
 * @brief 停止时钟。停止后画面保持不动。
 */
void clock_stop(void)
{
    s_running = 0U;
}

/**
 * @brief 查询时钟是否在运行。
 */
uint8_t clock_running(void)
{
    return s_running;
}

/**
 * @brief 主循环轮询：每秒重画并局刷；到全刷间隔时改用 baseline 清残影。
 *
 * 同一秒内多次调用不会重复刷屏。局部刷新约 0.5 s，全刷约 6.5 s；
 * 两者都在主循环里同步执行。
 */
void clock_poll(void)
{
    uint32_t sec;

    if (s_running == 0U) {
        return;
    }

    sec = (s_base_sec + (bsp_millis() - s_base_ms) / 1000U) % 86400U;
    if (sec == s_last_sec) {
        return;
    }
    s_last_sec = sec;

    clock_draw(sec);

    /* 无符号差值在跨零点时仍然正确（远大于间隔 → 触发一次全刷） */
    if ((sec - s_last_full_sec) >= CLOCK_FULL_REFRESH_SEC) {
        s_last_full_sec = sec;
        (void)display_baseline(&s_last_flush_ms);
    } else {
        display_status_t status = display_flush_partial(&s_last_flush_ms);

        if (status == DISPLAY_ERR_NO_BASELINE) {
            /* 中途被全刷过（例如主机发了 flush），重新建立 baseline */
            s_last_full_sec = sec;
            (void)display_baseline(&s_last_flush_ms);
        }
    }
    s_ticks++;
}

/**
 * @brief 已完成的秒刷新次数（status 命令用）。
 */
uint32_t clock_ticks(void)
{
    return s_ticks;
}

/**
 * @brief 最近一次刷新耗时，毫秒（status 命令用）。
 */
uint32_t clock_last_flush_ms(void)
{
    return s_last_flush_ms;
}

/**
 * @brief 读取当前时间；时钟未运行且从未启动时返回 00:00:00。
 *
 * @param hh/mm/ss 输出指针，均不能为 NULL
 */
void clock_now(int *hh, int *mm, int *ss)
{
    uint32_t sec = s_base_sec;

    if (s_running != 0U) {
        sec = (s_base_sec + (bsp_millis() - s_base_ms) / 1000U) % 86400U;
    }
    *hh = (int)((sec / 3600U) % 24U);
    *mm = (int)((sec / 60U) % 60U);
    *ss = (int)(sec % 60U);
}