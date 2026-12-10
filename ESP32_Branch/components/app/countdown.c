/**
 * @file  countdown.c
 * @brief 下班倒计时页：网页设置目标时间，设备按秒推进。
 *
 * 刷新策略与时钟页一致：
 * - countdown_start() 画整页并建立局刷基准（双 bank + 全刷，约 6.2 s）；
 * - 每秒只把大号数字窗口写回面板（局刷，约 0.5 s）；
 * - 跨分钟时整屏局刷，更新底部的当前时间；
 * - 「距下班」与「已下班」切换、或首字「1」造成整行位移时整屏刷新；
 * - 每 5 分钟全刷一次清残影。
 */
#include "countdown.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "epd.h"
#include "epd_gfx.h"
#include "segfont.h"

#include "nvs.h"

#define TIME_VALID_THRESHOLD 1700000000LL /* 2023-11，SNTP 未对时前不启动 */
#define COUNTDOWN_NVS_NAMESPACE "count_cfg"
#define COUNTDOWN_FULL_REFRESH_SEC (5U * 60U)
#define COUNTDOWN_DEFAULT_HOUR 18U
#define COUNTDOWN_DEFAULT_MINUTE 0U
#define COUNTDOWN_DEFAULT_CYCLE 30U
#define COUNTDOWN_MIN_CYCLE 10U
#define COUNTDOWN_MAX_CYCLE 600U

#define COUNTDOWN_TIME_THICKNESS 6U
#define COUNTDOWN_ICON_SIZE 32
#define COUNTDOWN_ICON_X 10
#define COUNTDOWN_ICON_Y 6
#define COUNTDOWN_LABEL_X 52
#define COUNTDOWN_LABEL_Y 6
#define COUNTDOWN_TARGET_Y 14
#define COUNTDOWN_TARGET_MARGIN 6
#define COUNTDOWN_TIME_Y 46
#define COUNTDOWN_CLOCK_Y 100

/* 32x32 手提箱图标：实心箱体、白色横带与锁扣，1 = 墨点。 */
static const uint8_t s_briefcase[COUNTDOWN_ICON_SIZE * 4] = {
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x1F, 0xFC, 0x00,
    0x00, 0x3F, 0xFE, 0x00,
    0x00, 0x30, 0x06, 0x00,
    0x00, 0x30, 0x06, 0x00,
    0x00, 0x30, 0x06, 0x00,
    0x0F, 0xFF, 0xFF, 0xF0,
    0x1F, 0xFF, 0xFF, 0xF8,
    0x3F, 0xFF, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFF, 0xFC,
    0x30, 0x03, 0xC0, 0x0C,
    0x30, 0x03, 0xC0, 0x0C,
    0x30, 0x03, 0xC0, 0x0C,
    0x3F, 0xFF, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFF, 0xFC,
    0x1F, 0xFF, 0xFF, 0xF8,
    0x0F, 0xFF, 0xFF, 0xF0,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
};

typedef struct {
    int sec_of_day;
    bool after;
    int16_t shift; /* 大号数字首字的墨迹留白，变化时整行会横向移动 */
} countdown_state_t;

static countdown_config_t s_cfg = {
    .hour = COUNTDOWN_DEFAULT_HOUR,
    .minute = COUNTDOWN_DEFAULT_MINUTE,
    .mode = DISPLAY_CLOCK,
    .cycle_sec = COUNTDOWN_DEFAULT_CYCLE,
    .show_seconds = false,
};
static bool s_cfg_loaded;
static bool s_running;
static int s_last_tick = -1;
static time_t s_last_full;
static bool s_last_after;
static int16_t s_last_shift = -32768;

static void countdown_config_load(void)
{
    nvs_handle_t handle;
    uint8_t value8;
    uint16_t value16;

    s_cfg_loaded = true;
    if (nvs_open(COUNTDOWN_NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return;
    }

    if (nvs_get_u8(handle, "hour", &value8) == ESP_OK && value8 < 24U) {
        s_cfg.hour = value8;
    }
    if (nvs_get_u8(handle, "minute", &value8) == ESP_OK && value8 < 60U) {
        s_cfg.minute = value8;
    }
    if (nvs_get_u8(handle, "mode", &value8) == ESP_OK &&
        value8 < (uint8_t)DISPLAY_MODE_COUNT) {
        s_cfg.mode = (display_mode_t)value8;
    }
    if (nvs_get_u16(handle, "cycle", &value16) == ESP_OK &&
        value16 >= COUNTDOWN_MIN_CYCLE && value16 <= COUNTDOWN_MAX_CYCLE) {
        s_cfg.cycle_sec = value16;
    }
    if (nvs_get_u8(handle, "secs", &value8) == ESP_OK) {
        s_cfg.show_seconds = (value8 != 0U);
    }
    nvs_close(handle);
}

countdown_config_t countdown_config(void)
{
    if (!s_cfg_loaded) {
        countdown_config_load();
    }
    return s_cfg;
}

esp_err_t countdown_config_save(const countdown_config_t *cfg)
{
    nvs_handle_t handle;
    uint16_t cycle;
    esp_err_t err;

    if (cfg == NULL || cfg->hour >= 24U || cfg->minute >= 60U ||
        (unsigned)cfg->mode >= (unsigned)DISPLAY_MODE_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }

    cycle = cfg->cycle_sec;
    if (cycle < COUNTDOWN_MIN_CYCLE) {
        cycle = COUNTDOWN_MIN_CYCLE;
    } else if (cycle > COUNTDOWN_MAX_CYCLE) {
        cycle = COUNTDOWN_MAX_CYCLE;
    }

    err = nvs_open(COUNTDOWN_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_u8(handle, "hour", cfg->hour);
    if (err == ESP_OK) {
        err = nvs_set_u8(handle, "minute", cfg->minute);
    }
    if (err == ESP_OK) {
        err = nvs_set_u8(handle, "mode", (uint8_t)cfg->mode);
    }
    if (err == ESP_OK) {
        err = nvs_set_u16(handle, "cycle", cycle);
    }
    if (err == ESP_OK) {
        err = nvs_set_u8(handle, "secs", cfg->show_seconds ? 1U : 0U);
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        return err;
    }

    s_cfg = *cfg;
    s_cfg.cycle_sec = cycle;
    s_cfg_loaded = true;
    return ESP_OK;
}

const char *countdown_mode_name(display_mode_t mode)
{
    switch (mode) {
    case DISPLAY_COUNTDOWN:
        return "countdown";
    case DISPLAY_CYCLE:
        return "cycle";
    default:
        return "clock";
    }
}

static countdown_state_t countdown_state_at(time_t now)
{
    countdown_config_t cfg = countdown_config();
    countdown_state_t state;
    struct tm tm;
    int target_sec;
    int diff;

    localtime_r(&now, &tm);
    state.sec_of_day = tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec;

    target_sec = cfg.hour * 3600 + cfg.minute * 60;
    diff = state.sec_of_day - target_sec;
    state.after = (diff >= 0);
    if (!state.after) {
        diff = -diff;
    }

    state.shift = segfont_ink_left((char)('0' + (diff / 3600) / 10),
                                   COUNTDOWN_TIME_THICKNESS);
    return state;
}

static void countdown_draw(time_t now)
{
    countdown_config_t cfg = countdown_config();
    struct tm tm;
    char big[16];
    char target[32];
    char clock_line[32];
    int16_t w = (int16_t)epd_gfx_width();
    int16_t h = (int16_t)epd_gfx_height();
    int target_sec;
    int now_sec;
    bool after;
    int diff;

    localtime_r(&now, &tm);
    now_sec = tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec;
    target_sec = cfg.hour * 3600 + cfg.minute * 60;
    after = (now_sec >= target_sec);
    diff = after ? now_sec - target_sec : target_sec - now_sec;

    epd_gfx_clear(EPD_COLOR_WHITE);
    epd_gfx_rect(0, 0, w, h, EPD_COLOR_BLACK);

    epd_gfx_bitmap(COUNTDOWN_ICON_X, COUNTDOWN_ICON_Y, COUNTDOWN_ICON_SIZE,
                   COUNTDOWN_ICON_SIZE, s_briefcase, EPD_COLOR_BLACK,
                   EPD_GFX_TRANSPARENT);
    epd_gfx_utf8_string(COUNTDOWN_LABEL_X, COUNTDOWN_LABEL_Y,
                        after ? "已下班" : "距下班", EPD_COLOR_BLACK,
                        EPD_GFX_TRANSPARENT, 2);

    snprintf(target, sizeof(target), "%02u:%02u",
             (unsigned)cfg.hour, (unsigned)cfg.minute);
    int16_t target_w = (int16_t)(strlen(target) * 6 * 2);
    epd_gfx_string((int16_t)(w - COUNTDOWN_TARGET_MARGIN - target_w),
                   COUNTDOWN_TARGET_Y, target, EPD_COLOR_BLACK,
                   EPD_GFX_TRANSPARENT, 2);

    if (cfg.show_seconds) {
        snprintf(big, sizeof(big), "%02d:%02d:%02d",
                 diff / 3600, (diff / 60) % 60, diff % 60);
    } else {
        snprintf(big, sizeof(big), "%02d:%02d",
                 diff / 3600, (diff / 60) % 60);
    }
    int16_t time_w = segfont_width(big);
    int16_t x = (int16_t)((w - time_w) / 2 -
                          segfont_ink_left(big[0], COUNTDOWN_TIME_THICKNESS) /
                              2);
    segfont_draw(x, COUNTDOWN_TIME_Y, big, COUNTDOWN_TIME_THICKNESS);

    snprintf(clock_line, sizeof(clock_line), "当前时间 %02d:%02d",
             tm.tm_hour, tm.tm_min);
    int16_t clock_w = epd_gfx_utf8_width_scaled(clock_line, 2, 1);
    epd_gfx_utf8_string_scaled((int16_t)((w - clock_w) / 2), COUNTDOWN_CLOCK_Y,
                               clock_line, EPD_COLOR_BLACK,
                               EPD_GFX_TRANSPARENT, 2, 1);
}

void countdown_start(void)
{
    time_t now = time(NULL);
    countdown_state_t state;
    countdown_config_t cfg;

    if (now <= (time_t)TIME_VALID_THRESHOLD) {
        return;
    }

    cfg = countdown_config();
    state = countdown_state_at(now);
    epd_gfx_lock();
    countdown_draw(now);
    epd_gfx_flush_base();
    epd_gfx_unlock();

    s_last_tick = cfg.show_seconds ? state.sec_of_day
                                   : state.sec_of_day / 60;
    s_last_after = state.after;
    s_last_shift = state.shift;
    s_last_full = now;
    s_running = true;
}

void countdown_poll(void)
{
    time_t now;
    countdown_state_t state;
    countdown_config_t cfg;
    struct tm tm;
    int tick;

    if (!s_running) {
        return;
    }

    now = time(NULL);
    if (now <= (time_t)TIME_VALID_THRESHOLD) {
        return;
    }

    cfg = countdown_config();
    state = countdown_state_at(now);
    tick = cfg.show_seconds ? state.sec_of_day : state.sec_of_day / 60;
    if (tick == s_last_tick) {
        return;
    }
    s_last_tick = tick;
    localtime_r(&now, &tm);

    epd_gfx_lock();
    countdown_draw(now);

    bool state_changed = (state.after != s_last_after) ||
                         (state.shift != s_last_shift);
    s_last_after = state.after;
    s_last_shift = state.shift;

    if (state_changed ||
        now - s_last_full >= (time_t)COUNTDOWN_FULL_REFRESH_SEC) {
        s_last_full = now;
        epd_gfx_flush_base();
    } else if (!cfg.show_seconds || tm.tm_sec == 0) {
        /* 不显示秒时每分钟整屏局刷一次；显示秒时跨分钟也整屏局刷，
         * 更新底部的当前时间。 */
        epd_gfx_flush_partial();
    } else {
        epd_gfx_flush_partial_window(2, 42, 246, 50);
    }
    epd_gfx_unlock();
}

bool countdown_running(void)
{
    return s_running;
}

void countdown_stop(void)
{
    s_running = false;
}