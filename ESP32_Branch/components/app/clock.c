/**
 * @file  clock.c
 * @brief 时钟页：时间来自 SNTP 同步后的系统时钟。
 *
 * 刷新策略：
 * - clock_start() 画整页并做 baseline（双 bank + 全刷，约 6.2 s）；
 * - 显示到秒，每秒局部刷新一次（局部 LUT + 0xC7，约 0.5 s）；
 * - 时间行按墨迹居中；首字「1」的墨迹偏右，整块会随之为它左移；
 * - 小时从 0/2 切到 1 开头（10:00、20:00）时位置变化，做一次整屏刷新，
 *   避免旧首字残影叠在新首字上；
 * - 每 5 分钟做一次全刷清除残影。
 */
#include "clock.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "epd.h"
#include "epd_gfx.h"
#include "lunar.h"
#include "wifi_prov.h"

#include "nvs.h"

#define CLOCK_FULL_REFRESH_SEC (5U * 60U)
#define TIME_VALID_THRESHOLD 1700000000LL /* 2023-11，SNTP 未对时前不启动 */
#define CLOCK_NVS_NAMESPACE "clock_cfg"
#define CLOCK_NVS_FONT_KEY "font"

#define SEG_W 30
#define SEG_H 46
#define SEG_GAP 4

static bool s_running;
static int s_last_sec = -1;
static time_t s_last_full;
static uint32_t s_ticks;
static clock_font_t s_font = CLOCK_FONT_CLASSIC;
static bool s_font_loaded;
static int16_t s_last_shift = -32768;

static const char *const s_weekdays[] = {
    "日", "一", "二", "三", "四", "五", "六",
};

/* 七段数码管段表：bit0=A 上、1=B 右上、2=C 右下、3=D 下、
 * 4=E 左下、5=F 左上、6=G 中。 */
static const uint8_t s_seg_map[10] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F,
};

static int16_t clock_time_width(const char *text, clock_font_t font)
{
    if (font == CLOCK_FONT_CLASSIC) {
        return (int16_t)(strlen(text) * 6 * 5);
    }

    int16_t width = 0;
    int count = 0;

    for (const char *p = text; *p != '\0'; p++) {
        width = (int16_t)(width + ((*p == ':') ? 12 : SEG_W));
        count++;
    }
    if (count > 1) {
        width = (int16_t)(width + (count - 1) * SEG_GAP);
    }
    return width;
}

/* 一条横段：两端沿 45° 收窄，模拟数码管笔画的斜切端头。 */
static void clock_seg_h(int16_t left, int16_t center_y, int16_t right,
                        uint8_t thickness)
{
    int16_t half = (int16_t)(thickness / 2);

    for (int16_t d = -half; d <= half; d++) {
        int16_t inset = (d < 0) ? (int16_t)-d : d;
        int16_t x0 = (int16_t)(left + inset);
        int16_t x1 = (int16_t)(right - inset);

        if (x1 >= x0) {
            epd_gfx_hline(x0, (int16_t)(center_y + d),
                          (int16_t)(x1 - x0 + 1), EPD_COLOR_BLACK);
        }
    }
}

/* 一条竖段：上下两端同样 45° 收窄。 */
static void clock_seg_v(int16_t center_x, int16_t top, int16_t bottom,
                        uint8_t thickness)
{
    int16_t half = (int16_t)(thickness / 2);

    for (int16_t d = -half; d <= half; d++) {
        int16_t inset = (d < 0) ? (int16_t)-d : d;
        int16_t y0 = (int16_t)(top + inset);
        int16_t y1 = (int16_t)(bottom - inset);

        if (y1 >= y0) {
            epd_gfx_vline((int16_t)(center_x + d), y0,
                          (int16_t)(y1 - y0 + 1), EPD_COLOR_BLACK);
        }
    }
}

/* 数码管字形在其格子内的左侧留白：用于按墨迹而不是格子居中。
 * 「1」只有右侧两条竖段，留白最大；「3」「7」的横段端头稍缩进。 */
static int16_t clock_seg_ink_left(char ch, uint8_t thickness)
{
    if (ch == '1') {
        return (int16_t)(SEG_W - 1 - thickness);
    }
    if (ch == '3' || ch == '7') {
        return (int16_t)(thickness / 2);
    }
    return 0;
}

static void clock_time_segment(int16_t x, int16_t y, const char *text,
                               uint8_t thickness)
{
    int16_t cx = x;
    int16_t half = SEG_H / 2;
    int16_t xa = (int16_t)(thickness / 2);
    int16_t xb = (int16_t)(SEG_W - 1 - thickness / 2);
    int16_t yt = (int16_t)(thickness / 2);
    int16_t ym = (int16_t)half;
    int16_t yb = (int16_t)(SEG_H - 1 - thickness / 2);

    for (const char *p = text; *p != '\0'; p++) {
        if (*p == ':') {
            int16_t dx = (int16_t)(cx + (12 - thickness) / 2);

            epd_gfx_fill_rect(dx, (int16_t)(y + 13), thickness, thickness,
                              EPD_COLOR_BLACK);
            epd_gfx_fill_rect(dx, (int16_t)(y + SEG_H - 13 - thickness),
                              thickness, thickness, EPD_COLOR_BLACK);
            cx = (int16_t)(cx + 12 + SEG_GAP);
            continue;
        }
        if (*p < '0' || *p > '9') {
            cx = (int16_t)(cx + SEG_W + SEG_GAP);
            continue;
        }

        uint8_t seg = s_seg_map[*p - '0'];

        if (seg & 0x01) { /* A */
            clock_seg_h((int16_t)(cx + xa), (int16_t)(y + yt),
                        (int16_t)(cx + xb), thickness);
        }
        if (seg & 0x02) { /* B */
            clock_seg_v((int16_t)(cx + xb), (int16_t)(y + yt),
                        (int16_t)(y + ym - thickness / 2), thickness);
        }
        if (seg & 0x04) { /* C */
            clock_seg_v((int16_t)(cx + xb), (int16_t)(y + ym + thickness / 2),
                        (int16_t)(y + yb), thickness);
        }
        if (seg & 0x08) { /* D */
            clock_seg_h((int16_t)(cx + xa), (int16_t)(y + yb),
                        (int16_t)(cx + xb), thickness);
        }
        if (seg & 0x10) { /* E */
            clock_seg_v((int16_t)(cx + xa), (int16_t)(y + ym + thickness / 2),
                        (int16_t)(y + yb), thickness);
        }
        if (seg & 0x20) { /* F */
            clock_seg_v((int16_t)(cx + xa), (int16_t)(y + yt),
                        (int16_t)(y + ym - thickness / 2), thickness);
        }
        if (seg & 0x40) { /* G */
            clock_seg_h((int16_t)(cx + xa), (int16_t)(y + ym),
                        (int16_t)(cx + xb), thickness);
        }
        cx = (int16_t)(cx + SEG_W + SEG_GAP);
    }
}

/* 当前小时首字造成的横向修正量；小时从 0/2 开头切到 1 开头时会变化。
 * 位置变化时做一次整屏刷新，避免旧字残影叠在新首字上。 */
static int16_t clock_time_shift(int hour)
{
    if (s_font == CLOCK_FONT_CLASSIC) {
        return 0;
    }
    uint8_t thickness = (s_font == CLOCK_FONT_SEGMENT) ? 6 : 4;

    return (int16_t)(clock_seg_ink_left((char)('0' + hour / 10), thickness) / 2);
}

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
    int16_t text_w = clock_time_width(text, s_font);
    if (s_font == CLOCK_FONT_CLASSIC) {
        epd_gfx_string((int16_t)((w - text_w) / 2), 17, text,
                       EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 5);
    } else {
        uint8_t thickness = (s_font == CLOCK_FONT_SEGMENT) ? 6 : 4;
        int16_t x = (int16_t)((w - text_w) / 2 -
                              clock_seg_ink_left(text[0], thickness) / 2);

        clock_time_segment(x, 14, text, thickness);
    }

    snprintf(date, sizeof(date), "%04d年%02d月%02d日 星期%s",
             tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday,
             s_weekdays[tm->tm_wday % 7]);
    int16_t date_w = epd_gfx_utf8_width_scaled(date, 2, 1);
    epd_gfx_utf8_string_scaled((int16_t)((w - date_w) / 2), 66, date,
                               EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 2, 1);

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

static void clock_font_load(void)
{
    nvs_handle_t handle;
    uint8_t value;

    s_font_loaded = true;
    if (nvs_open(CLOCK_NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return;
    }
    if (nvs_get_u8(handle, CLOCK_NVS_FONT_KEY, &value) == ESP_OK &&
        value < CLOCK_FONT_COUNT) {
        s_font = (clock_font_t)value;
    }
    nvs_close(handle);
}

void clock_start(void)
{
    time_t now = time(NULL);
    struct tm tm;

    clock_font_load();

    if (now <= (time_t)TIME_VALID_THRESHOLD) {
        return;
    }

    localtime_r(&now, &tm);
    epd_gfx_lock();
    clock_draw(&tm);
    epd_gfx_flush_base();
    epd_gfx_unlock();

    s_last_sec = tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec;
    s_last_shift = clock_time_shift(tm.tm_hour);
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
    s_last_shift = clock_time_shift(tm.tm_hour);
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

    int16_t shift = clock_time_shift(tm.tm_hour);
    bool shift_changed = (shift != s_last_shift);

    s_last_shift = shift;

    /* 首字「1」与其他数字的墨迹宽度不同，换到 10/20 点时整块会横向移动。
     * 此时整屏刷新，清掉旧位置残留的字形。 */
    if (shift_changed || now - s_last_full >= (time_t)CLOCK_FULL_REFRESH_SEC) {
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

clock_font_t clock_font(void)
{
    if (!s_font_loaded) {
        clock_font_load();
    }
    return s_font;
}

const char *clock_font_name(clock_font_t font)
{
    switch (font) {
    case CLOCK_FONT_SEGMENT:
        return "segment";
    case CLOCK_FONT_SEGMENT_THIN:
        return "thin";
    default:
        return "classic";
    }
}

esp_err_t clock_set_font(clock_font_t font)
{
    if ((unsigned)font >= (unsigned)CLOCK_FONT_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }

    nvs_handle_t handle;
    esp_err_t err = nvs_open(CLOCK_NVS_NAMESPACE, NVS_READWRITE, &handle);

    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_u8(handle, CLOCK_NVS_FONT_KEY, (uint8_t)font);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        return err;
    }

    s_font = font;

    /* 时钟正在走时：立即按新字体重画并重建局刷基准（全刷约 6.2 s）。 */
    if (s_running) {
        time_t now = time(NULL);
        struct tm tm;

        if (now > (time_t)TIME_VALID_THRESHOLD) {
            localtime_r(&now, &tm);
            epd_gfx_lock();
            clock_draw(&tm);
            epd_gfx_flush_base();
            epd_gfx_unlock();
            s_last_sec = tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec;
            s_last_shift = clock_time_shift(tm.tm_hour);
            s_last_full = now;
        }
    }
    return ESP_OK;
}