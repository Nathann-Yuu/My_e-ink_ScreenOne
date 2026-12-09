/**
 * @file  clock.c
 * @brief 时钟页：时间来自 SNTP 同步后的系统时钟。
 *
 * 刷新策略：
 * - clock_start() 画整页并做 baseline（双 bank + 全刷，约 6.2 s）；
 * - 显示到秒，每秒局部刷新一次（局部 LUT + 0xC7，约 0.5 s）；
 * - 内容固定不偏移，避免日期/时间周期性左右跳动；
 * - 每 10 分钟做一次全刷清除残影。
 */
#include "clock.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "epd.h"
#include "epd_gfx.h"
#include "lunar.h"
#include "wifi_prov.h"

#define CLOCK_FULL_REFRESH_SEC (10U * 60U)
#define TIME_VALID_THRESHOLD 1700000000LL /* 2023-11，SNTP 未对时前不启动 */

static bool s_running;
static int s_last_sec = -1;
static time_t s_last_full;
static uint32_t s_ticks;

static const char *const s_weekdays[] = {
    "日", "一", "二", "三", "四", "五", "六",
};

static void clock_draw(const struct tm *tm)
{
    int16_t w = (int16_t)epd_gfx_width();
    int16_t h = (int16_t)epd_gfx_height();
    char text[16];
    char date[48];
    char lunar[32];

    epd_gfx_clear(EPD_COLOR_WHITE);
    epd_gfx_rect(0, 0, w, h, EPD_COLOR_BLACK);

    snprintf(text, sizeof(text), "%02d:%02d:%02d",
             tm->tm_hour, tm->tm_min, tm->tm_sec);
    int16_t text_w = (int16_t)strlen(text) * 6 * 5;
    epd_gfx_string((int16_t)((w - text_w) / 2), 17, text,
                   EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 5);

    snprintf(date, sizeof(date), "%04d年%02d月%02d日 星期%s",
             tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday,
             s_weekdays[tm->tm_wday % 7]);
    int16_t date_w = epd_gfx_utf8_width(date, 1);
    epd_gfx_utf8_string((int16_t)((w - date_w) / 2), 63, date,
                        EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);

    lunar_date_t ld;
    if (lunar_from_solar(tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday, &ld)) {
        snprintf(lunar, sizeof(lunar), "农历%s%s%s",
                 ld.leap ? "闰" : "", lunar_month_name(ld.month),
                 lunar_day_name(ld.day));
    } else {
        snprintf(lunar, sizeof(lunar), "农历--");
    }
    int16_t lunar_w = epd_gfx_utf8_width(lunar, 1);
    epd_gfx_utf8_string((int16_t)((w - lunar_w) / 2), 88, lunar,
                        EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);

    /* 底部右侧小字显示当前 IP，方便在同一局域网里直接打开控制台。 */
    char ip_line[24];
    snprintf(ip_line, sizeof(ip_line), "IP %s", wifi_prov_ip());
    int16_t ip_w = (int16_t)strlen(ip_line) * 6;
    epd_gfx_string((int16_t)(w - ip_w - 6), (int16_t)(h - 14), ip_line,
                   EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
}

void clock_start(void)
{
    time_t now = time(NULL);
    struct tm tm;

    if (now <= (time_t)TIME_VALID_THRESHOLD) {
        return;
    }

    localtime_r(&now, &tm);
    epd_gfx_lock();
    clock_draw(&tm);
    epd_gfx_flush_base();
    epd_gfx_unlock();

    s_last_sec = tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec;
    s_last_full = now;
    s_ticks = 0U;
    s_running = true;
}

void clock_refresh(void)
{
    if (!s_running) {
        return;
    }

    time_t now = time(NULL);
    struct tm tm;

    if (now <= (time_t)TIME_VALID_THRESHOLD) {
        return;
    }

    localtime_r(&now, &tm);
    epd_gfx_lock();
    clock_draw(&tm);
    epd_gfx_flush_base();
    epd_gfx_unlock();

    s_last_sec = tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec;
    s_last_full = now;
}

void clock_poll(void)
{
    if (!s_running) {
        return;
    }

    time_t now = time(NULL);
    if (now <= (time_t)TIME_VALID_THRESHOLD) {
        return;
    }

    struct tm tm;
    localtime_r(&now, &tm);

    int sec = tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec;
    if (sec == s_last_sec) {
        return;
    }
    s_last_sec = sec;

    epd_gfx_lock();
    clock_draw(&tm);

    if (now - s_last_full >= (time_t)CLOCK_FULL_REFRESH_SEC) {
        s_last_full = now;
        epd_gfx_flush_base();
    } else if (tm.tm_sec == 0) {
        /* 每分钟整屏局刷一次，刷新日期/农历区域并清掉局部残影。 */
        epd_gfx_flush_partial();
    } else {
        /* 只重写时间文字窗口的 RAM；局刷波形仍扫全屏，静止黑框边缘会有轻微抖动。 */
        epd_gfx_flush_partial_window(2, 12, 246, 52);
    }
    epd_gfx_unlock();
    s_ticks++;
}

bool clock_running(void)
{
    return s_running;
}

void clock_stop(void)
{
    s_running = false;
}

uint32_t clock_ticks(void)
{
    return s_ticks;
}