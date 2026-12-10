/**
 * @file  app.c
 * @brief ESP32 应用：配网状态页 → SNTP 对时 → 时钟 / 下班倒计时页。
 *
 * 上电先显示配网提示（热点、网页地址、串口命令）。Wi-Fi 连上后启动 SNTP，
 * 时间有效即按网页保存的显示方式打开时钟或倒计时页，循环模式下两者按
 * 设定间隔轮流整屏刷新。
 */
#include "app.h"
#include "app_http.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "bsp_epd_port.h"
#include "bsp_led.h"
#include "bsp_system.h"
#include "clock.h"
#include "countdown.h"
#include "epd.h"
#include "epd_gfx.h"
#include "wifi_prov.h"

#include "sdkconfig.h"

#include "esp_log.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TIME_VALID_THRESHOLD 1700000000LL
/* 默认 Kconfig 是 1 小时；RTC 漂移在长时间运行后会影响分钟级显示，
 * 这里改为每 15 分钟重新对时一次。 */
#define SNTP_SYNC_INTERVAL_MS (15U * 60U * 1000U)

/* 墨水屏整屏刷新约 6 s，断网时不能跟着 Wi-Fi 状态每 15 s 翻一次：
 * 每次连接失败最多重绘一次状态页；失败 WIFI_FAIL_MAX 次，或断网超过
 * WIFI_GIVE_UP_US 仍未连上，就改画一张静态的“等待网络”页，不再刷新。 */
#define WIFI_FAIL_MAX 3
#define WIFI_GIVE_UP_US (120LL * 1000 * 1000)

static const char *TAG = "app";

static volatile bool s_manual;
static volatile bool s_resume;
static volatile bool s_sync_request;
static volatile bool s_manual_sync;
static bool s_page_countdown;
static time_t s_page_switch_at;

bool app_manual_mode(void)
{
    return s_manual;
}

void app_enter_manual(void)
{
    s_manual = true;
}

void app_resume_display(void)
{
    s_resume = true;
}

void app_request_time_sync(void)
{
    s_manual_sync = true;
    s_sync_request = true;
}

/* SNTP 同步完成后：手动请求的对时立即重开页面，滚动到新时间；
 * 每 15 分钟的定时对时不打断画面。 */
static void app_sntp_sync_cb(struct timeval *tv)
{
    (void)tv;

    if (s_manual_sync) {
        s_manual_sync = false;
        if (!s_manual) {
            s_resume = true;
        }
    }
}

/* 打开时钟或倒计时页；循环模式下记录下一次切换时间。 */
static void app_show_page(bool countdown)
{
    countdown_config_t cfg = countdown_config();

    if (countdown) {
        clock_stop();
        countdown_start();
    } else {
        countdown_stop();
        clock_start();
    }
    s_page_countdown = countdown;

    if (cfg.mode == DISPLAY_CYCLE) {
        s_page_switch_at = time(NULL) + (time_t)cfg.cycle_sec;
    }
}

/* 按网页保存的显示方式打开页面；循环模式从时钟页开始。 */
static void app_start_configured_page(void)
{
    app_show_page(countdown_config().mode == DISPLAY_COUNTDOWN);
}

/* 推进当前页面；循环模式下到时切换到另一页。 */
static void app_page_tick(void)
{
    if (s_page_countdown) {
        countdown_poll();
    } else {
        clock_poll();
    }

    if (countdown_config().mode == DISPLAY_CYCLE &&
        time(NULL) >= s_page_switch_at) {
        app_show_page(!s_page_countdown);
    }
}

/**
 * @brief LED 状态指示：
 * - 未配置/失败：1 Hz 慢闪
 * - 正在连接：5 Hz 快闪
 * - 已连接、等待对时：常亮
 * - 时钟运行：每秒 100 ms 心跳
 */
static void app_led_task(void *arg)
{
    (void)arg;

    for (;;) {
        if (clock_running() || countdown_running()) {
            bsp_led_set(1);
            vTaskDelay(pdMS_TO_TICKS(100));
            bsp_led_set(0);
            vTaskDelay(pdMS_TO_TICKS(900));
        } else if (wifi_prov_state() == WIFI_PROV_CONNECTED) {
            bsp_led_set(1);
            vTaskDelay(pdMS_TO_TICKS(500));
        } else {
            bsp_led_set(1);
            vTaskDelay(pdMS_TO_TICKS(100));
            bsp_led_set(0);
            vTaskDelay(pdMS_TO_TICKS(
                wifi_prov_state() == WIFI_PROV_CONNECTING ? 100 : 900));
        }
    }
}

static void app_draw_status(wifi_prov_state_t state, bool ntp_waiting)
{
    int16_t w = (int16_t)epd_gfx_width();
    char line[64];

    epd_gfx_clear(EPD_COLOR_WHITE);
    epd_gfx_rect(0, 0, w, (int16_t)epd_gfx_height(), EPD_COLOR_BLACK);
    epd_gfx_fill_rect(2, 2, (int16_t)(w - 4), 22, EPD_COLOR_BLACK);
    epd_gfx_string(8, 5, "SCREENONE SETUP", EPD_COLOR_WHITE,
                   EPD_GFX_TRANSPARENT, 2);

    switch (state) {
    case WIFI_PROV_CONNECTED:
        snprintf(line, sizeof(line), "Wi-Fi: connected %s", wifi_prov_ip());
        break;
    case WIFI_PROV_CONNECTING:
        snprintf(line, sizeof(line), "Wi-Fi: connecting...");
        break;
    case WIFI_PROV_FAILED:
        snprintf(line, sizeof(line), "Wi-Fi: connect failed, retrying");
        break;
    default:
        snprintf(line, sizeof(line), "Wi-Fi: not configured");
        break;
    }
    epd_gfx_string(8, 30, line, EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);

    snprintf(line, sizeof(line), "AP  : %s", wifi_prov_ap_ssid());
    epd_gfx_string(8, 42, line, EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    snprintf(line, sizeof(line), "PASS: %s", wifi_prov_ap_password());
    epd_gfx_string(8, 54, line, EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 66, "URL : http://192.168.4.1",
                   EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 78, "Serial commands:",
                   EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 90, "wifi / scan / status",
                   EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    if (ntp_waiting) {
        epd_gfx_string(8, 102, "NTP : waiting for time",
                       EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    } else {
        epd_gfx_string(8, 102, "type 'help' for details",
                       EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    }
}

/* 多次重连失败后的静态页：只画一次，之后由 Wi-Fi 重试任务在后台继续。 */
static void app_draw_waiting(void)
{
    int16_t w = (int16_t)epd_gfx_width();
    char line[64];

    epd_gfx_clear(EPD_COLOR_WHITE);
    epd_gfx_rect(0, 0, w, (int16_t)epd_gfx_height(), EPD_COLOR_BLACK);
    epd_gfx_fill_rect(2, 2, (int16_t)(w - 4), 22, EPD_COLOR_BLACK);
    epd_gfx_string(8, 5, "WAITING FOR NETWORK", EPD_COLOR_WHITE,
                   EPD_GFX_TRANSPARENT, 2);

    epd_gfx_string(8, 30, "Wi-Fi: cannot connect",
                   EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    snprintf(line, sizeof(line), "SSID: %s", wifi_prov_sta_ssid());
    epd_gfx_string(8, 42, line, EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 54, "Retry: every 15 s",
                   EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    snprintf(line, sizeof(line), "AP  : %s", wifi_prov_ap_ssid());
    epd_gfx_string(8, 66, line, EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    snprintf(line, sizeof(line), "PASS: %s", wifi_prov_ap_password());
    epd_gfx_string(8, 78, line, EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 90, "URL : http://192.168.4.1",
                   EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 102, "Serial: wifi / connect",
                   EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
}

static const char *const s_ntp_servers[] = {
    "ntp.tencent.com",
    "cn.pool.ntp.org",
    "ntp.aliyun.com",
};
static int s_ntp_rot;

static void app_start_sntp(void)
{
    const int total = (int)(sizeof(s_ntp_servers) / sizeof(s_ntp_servers[0]));
    int first = s_ntp_rot;

    setenv("TZ", "CST-8", 1);
    tzset();

    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_set_sync_interval(SNTP_SYNC_INTERVAL_MS);
    esp_sntp_set_time_sync_notification_cb(app_sntp_sync_cb);
    for (int i = 0; i < total && i < CONFIG_LWIP_SNTP_MAX_SERVERS; i++) {
        esp_sntp_setservername((uint8_t)i,
                               s_ntp_servers[(first + i) % total]);
    }
    s_ntp_rot = (first + 1) % total;
    esp_sntp_init();
    ESP_LOGI(TAG, "SNTP started (primary %s)", s_ntp_servers[first]);
}

/* 停掉当前 SNTP 并立即重新发起：清掉旧连接上的退避计时。 */
static void app_restart_sntp(const char *reason)
{
    ESP_LOGI(TAG, "restarting SNTP: %s", reason);
    esp_sntp_stop();
    app_start_sntp();
}

/* 独立任务维护 SNTP：开机首屏整屏刷新约 6 s，放在主循环里会把首次对时
 * 一起拖后；这里与刷屏并行，拿到 IP 就立即发请求。 */
static void app_ntp_task(void *arg)
{
    (void)arg;

    bool link_up = false;
    bool started = false;
    int ticks = 0;

    for (;;) {
        bool now_up = wifi_prov_connected();

        if (now_up && s_sync_request) {
            s_sync_request = false;
            app_restart_sntp("manual request");
            started = true;
        }

        if (now_up) {
            if (!started) {
                app_start_sntp();
                started = true;
            } else if (!link_up) {
                app_restart_sntp("link up");
            }
        }
        link_up = now_up;

        if (now_up && started &&
            time(NULL) <= (time_t)TIME_VALID_THRESHOLD) {
            /* lwIP 默认 15 s 才换服务器，首包丢了会拖很久；这里每 8 s
             * 主动重启一次并轮换主服务器，加快首次对时。 */
            if (++ticks >= 16) {
                ticks = 0;
                app_restart_sntp("waiting for time");
            }
        } else {
            ticks = 0;
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

/* 串口 clock 命令的入口：stop=1 停止，0 回到时钟页。 */
static int app_clock_command(int stop)
{
    if (stop) {
        clock_stop();
        countdown_stop();
        app_enter_manual();
        return 0;
    }
    /* 手动模式下先恢复显示；即使还没对时也这样做，让主循环去启动 SNTP，
     * 否则“clock stop”之后再输入 clock 会因时间无效而永远起不来。 */
    if (app_manual_mode()) {
        app_resume_display();
        return 0;
    }
    if (time(NULL) <= (time_t)TIME_VALID_THRESHOLD) {
        return -1;
    }
    /* 串口 clock 明确回到时钟页；循环模式下仍按保存的间隔继续轮换。 */
    app_show_page(false);
    return 0;
}

/* 串口 countdown 命令：切换显示页，目标时间沿用网页保存的设置。 */
static int app_countdown_command(int mode)
{
    countdown_config_t cfg = countdown_config();

    if (mode < (int)DISPLAY_CLOCK || mode >= (int)DISPLAY_MODE_COUNT) {
        return -1;
    }
    if (time(NULL) <= (time_t)TIME_VALID_THRESHOLD) {
        return -1;
    }

    cfg.mode = (display_mode_t)mode;
    if (countdown_config_save(&cfg) != ESP_OK) {
        return -1;
    }

    /* 交给主循环重开页面，避免与正在进行的刷新抢面板。 */
    app_resume_display();
    return 0;
}

void app_run(void)
{
    bsp_system_log_info();
    setenv("TZ", "CST-8", 1);
    tzset();

    bsp_led_init();
    bsp_led_set(1);
    bsp_delay_ms(300);
    bsp_led_set(0);

    ESP_LOGI(TAG, "EPD pins: SCK=18 MOSI=23 CS=4 DC=32 RST=33 BUSY=25");
    epd_init(EPD_REFRESH_FULL);
    ESP_LOGI(TAG, "EPD init done, invert=%u", epd_data_invert());
    epd_gfx_init();
    epd_gfx_set_rotation(EPD_ROT_90);

    esp_err_t err = wifi_prov_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi provisioning init failed: %s",
                 esp_err_to_name(err));
    }
    wifi_prov_set_clock_control(app_clock_command);
    wifi_prov_set_countdown_control(app_countdown_command);
    wifi_prov_set_time_sync_control(app_request_time_sync);

    err = app_http_start();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "display HTTP API not started: %s",
                 esp_err_to_name(err));
    }

    wifi_prov_state_t drawn_state = (wifi_prov_state_t)0xFF;
    bool link_up = false;
    bool waiting_drawn = false;
    int failures = 0;
    int64_t offline_since_us = 0;

    xTaskCreate(app_led_task, "led", 2048, NULL, 2, NULL);
    xTaskCreate(app_ntp_task, "ntp", 3072, NULL, 3, NULL);

    wifi_prov_state_t state = wifi_prov_state();
    app_draw_status(state, state == WIFI_PROV_CONNECTED);
    epd_gfx_flush();
    drawn_state = state;
    link_up = wifi_prov_connected();
    if (!link_up) {
        offline_since_us = esp_timer_get_time();
    }
    wifi_prov_state_t prev_state = state;

    bool clock_logged = false;
    while (true) {
        if (s_resume) {
            s_resume = false;
            s_manual = false;
            waiting_drawn = false;
            failures = 0;

            if (time(NULL) > (time_t)TIME_VALID_THRESHOLD) {
                app_start_configured_page();
                clock_logged = true;
            } else {
                state = wifi_prov_state();
                app_draw_status(state, state == WIFI_PROV_CONNECTED);
                epd_gfx_flush();
                clock_logged = false;
                drawn_state = state;
                link_up = wifi_prov_connected();
                offline_since_us = link_up ? 0 : esp_timer_get_time();
                prev_state = state;
            }
        }

        if (!clock_running() && !countdown_running()) {
            if (!s_manual) {
                bool now_up = wifi_prov_connected();

                if (now_up) {
                    offline_since_us = 0;
                } else if (link_up) {
                    offline_since_us = esp_timer_get_time();
                }
                link_up = now_up;

                if (time(NULL) > (time_t)TIME_VALID_THRESHOLD) {
                    ESP_LOGI(TAG, "time synced, opening display page");
                    app_start_configured_page();
                    clock_logged = true;
                    continue;
                }

                state = wifi_prov_state();
                if (state == WIFI_PROV_CONNECTED) {
                    waiting_drawn = false;
                    failures = 0;
                    if (state != drawn_state) {
                        app_draw_status(state, true);
                        epd_gfx_flush();
                        drawn_state = state;
                    }
                } else if (!waiting_drawn) {
                    if (state == WIFI_PROV_FAILED &&
                        prev_state != WIFI_PROV_FAILED) {
                        failures++;
                    }

                    int64_t now_us = esp_timer_get_time();
                    bool exhausted =
                        failures >= WIFI_FAIL_MAX ||
                        (offline_since_us != 0 &&
                         now_us - offline_since_us >= WIFI_GIVE_UP_US);

                    if (exhausted) {
                        ESP_LOGI(TAG, "cannot connect, showing waiting page");
                        app_draw_waiting();
                        epd_gfx_flush();
                        drawn_state = state;
                        waiting_drawn = true;
                    } else if (state == WIFI_PROV_FAILED &&
                               state != drawn_state) {
                        app_draw_status(state, false);
                        epd_gfx_flush();
                        drawn_state = state;
                    }
                }
                prev_state = state;
            }
            vTaskDelay(pdMS_TO_TICKS(500));
        } else {
            if (!s_manual) {
                app_page_tick();
            }
            if (!clock_logged) {
                clock_logged = true;
                ESP_LOGI(TAG, "display page running");
            }
            vTaskDelay(pdMS_TO_TICKS(200));
        }
    }
}