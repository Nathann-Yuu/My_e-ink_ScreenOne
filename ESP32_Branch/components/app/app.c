/**
 * @file  app.c
 * @brief ESP32 应用：配网状态页 → SNTP 对时 → 时钟页。
 *
 * 上电先显示配网提示（热点、网页地址、串口命令）。Wi-Fi 连上后启动 SNTP，
 * 时间有效即切到时钟页，之后按秒局部刷新。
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
#include "epd.h"
#include "epd_gfx.h"
#include "wifi_prov.h"

#include "esp_log.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TIME_VALID_THRESHOLD 1700000000LL

static const char *TAG = "app";

static volatile bool s_manual;
static volatile bool s_resume;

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
        if (clock_running()) {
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

static void app_draw_status(wifi_prov_state_t state)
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
    epd_gfx_string(8, 102, "type 'help' for details",
                   EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
}

static void app_start_sntp(void)
{
    setenv("TZ", "CST-8", 1);
    tzset();

    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "ntp.aliyun.com");
    esp_sntp_setservername(1, "cn.pool.ntp.org");
    esp_sntp_init();
    ESP_LOGI(TAG, "SNTP started");
}

/* 串口 clock 命令的入口：stop=1 停止，0 回到时钟页。 */
static int app_clock_command(int stop)
{
    if (stop) {
        clock_stop();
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
    if (clock_running()) {
        clock_refresh();
    } else {
        clock_start();
    }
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

    err = app_http_start();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "display HTTP API not started: %s",
                 esp_err_to_name(err));
    }

    wifi_prov_state_t drawn_state = (wifi_prov_state_t)0xFF;
    bool ntp_started = false;

    xTaskCreate(app_led_task, "led", 2048, NULL, 2, NULL);

    app_draw_status(wifi_prov_state());
    epd_gfx_flush();
    drawn_state = wifi_prov_state();

    bool clock_logged = false;
    while (true) {
        if (s_resume) {
            s_resume = false;
            s_manual = false;

            if (time(NULL) > (time_t)TIME_VALID_THRESHOLD) {
                if (clock_running()) {
                    clock_refresh();
                } else {
                    clock_start();
                }
                clock_logged = true;
            } else {
                app_draw_status(wifi_prov_state());
                epd_gfx_flush();
                clock_logged = false;
            }
            drawn_state = wifi_prov_state();
        }

        if (!clock_running()) {
            if (!s_manual) {
                if (wifi_prov_connected() && !ntp_started) {
                    app_start_sntp();
                    ntp_started = true;
                }

                if (ntp_started && time(NULL) > (time_t)TIME_VALID_THRESHOLD) {
                    ESP_LOGI(TAG, "time synced, switching to clock page");
                    clock_start();
                    clock_logged = true;
                    continue;
                }

                wifi_prov_state_t state = wifi_prov_state();
                if (state != drawn_state) {
                    app_draw_status(state);
                    epd_gfx_flush();
                    drawn_state = state;
                }
            }
            vTaskDelay(pdMS_TO_TICKS(500));
        } else {
            if (!s_manual) {
                clock_poll();
            }
            if (!clock_logged) {
                clock_logged = true;
                ESP_LOGI(TAG, "clock page running");
            }
            vTaskDelay(pdMS_TO_TICKS(200));
        }
    }
}