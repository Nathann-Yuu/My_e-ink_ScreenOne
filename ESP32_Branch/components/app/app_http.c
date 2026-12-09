/**
 * @file  app_http.c
 * @brief 显示推送 API：网页把内容转成 1bpp 位图后 POST 到设备。
 *
 * 位图格式：250x122 行优先，每行 32 字节（MSB first），1 = 黑。
 * 推送默认走整屏刷新（约 6.2 s），保证任意内容没有残影。
 */
#include "app_http.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "clock.h"
#include "epd.h"
#include "epd_gfx.h"
#include "wifi_prov.h"

#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_system.h"
#include "esp_timer.h"

#define PUSH_WIDTH 250
#define PUSH_HEIGHT 122
#define PUSH_STRIDE 32
#define PUSH_BYTES (PUSH_HEIGHT * PUSH_STRIDE)
#define TIME_VALID_THRESHOLD 1700000000LL

static const char *TAG = "app_http";

static int read_body(httpd_req_t *req, char *buf, size_t cap)
{
    size_t received = 0U;

    if ((size_t)req->content_len >= cap) {
        return -1;
    }

    while (received < (size_t)req->content_len) {
        int r = httpd_req_recv(req, buf + received,
                               (size_t)req->content_len - received);

        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (r <= 0) {
            return -1;
        }
        received += (size_t)r;
    }
    buf[received] = '\0';
    return (int)received;
}

static esp_err_t push_post(httpd_req_t *req)
{
    if (req->content_len != PUSH_BYTES) {
        char msg[64];
        snprintf(msg, sizeof(msg), "expected %u bytes, got %u",
                 (unsigned)PUSH_BYTES, (unsigned)req->content_len);
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, msg);
    }

    uint8_t *bits = malloc(PUSH_BYTES);
    if (bits == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "out of memory");
    }

    size_t got = 0U;
    while (got < PUSH_BYTES) {
        int r = httpd_req_recv(req, (char *)bits + got, PUSH_BYTES - got);

        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (r <= 0) {
            free(bits);
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                                       "incomplete body");
        }
        got += (size_t)r;
    }

    app_enter_manual();
    int64_t start_us = esp_timer_get_time();
    epd_gfx_lock();
    epd_gfx_bitmap(0, 0, PUSH_WIDTH, PUSH_HEIGHT, bits,
                   EPD_COLOR_BLACK, EPD_COLOR_WHITE);
    epd_gfx_flush();
    epd_gfx_unlock();
    free(bits);

    ESP_LOGI(TAG, "pushed %u bytes in %lld ms", (unsigned)PUSH_BYTES,
             (long long)((esp_timer_get_time() - start_us) / 1000));
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Connection", "close");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t control_post(httpd_req_t *req)
{
    char body[128];

    if (read_body(req, body, sizeof(body)) < 0) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad body");
    }

    if (strstr(body, "action=clock") != NULL) {
        app_resume_display();
    } else if (strstr(body, "action=invert") != NULL) {
        app_enter_manual();
        epd_gfx_lock();
        epd_gfx_invert();
        epd_gfx_flush_partial();
        epd_gfx_unlock();
    } else if (strstr(body, "action=refresh") != NULL) {
        epd_gfx_lock();
        epd_gfx_flush();
        epd_gfx_unlock();
    } else if (strstr(body, "action=partial") != NULL) {
        epd_gfx_lock();
        epd_gfx_flush_partial();
        epd_gfx_unlock();
    } else if (strstr(body, "action=test") != NULL) {
        app_enter_manual();
        epd_gfx_lock();
        epd_gfx_clear(EPD_COLOR_WHITE);
        epd_gfx_fill_rect(0, 0, PUSH_WIDTH / 2, PUSH_HEIGHT, EPD_COLOR_BLACK);
        epd_gfx_rect(0, 0, PUSH_WIDTH, PUSH_HEIGHT, EPD_COLOR_BLACK);
        epd_gfx_flush_base();
        epd_gfx_unlock();
    } else if (strstr(body, "action=clear") != NULL) {
        app_enter_manual();
        epd_gfx_lock();
        epd_gfx_clear(EPD_COLOR_WHITE);
        epd_gfx_flush();
        epd_gfx_unlock();
    } else {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "unknown action");
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Connection", "close");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t font_post(httpd_req_t *req)
{
    char body[64];
    clock_font_t font;

    if (read_body(req, body, sizeof(body)) < 0) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad body");
    }

    if (strstr(body, "font=segment") != NULL) {
        font = CLOCK_FONT_SEGMENT;
    } else if (strstr(body, "font=thin") != NULL) {
        font = CLOCK_FONT_SEGMENT_THIN;
    } else if (strstr(body, "font=classic") != NULL) {
        font = CLOCK_FONT_CLASSIC;
    } else {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                                   "unknown font");
    }

    esp_err_t err = clock_set_font(font);
    if (err != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   esp_err_to_name(err));
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Connection", "close");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t api_status_get(httpd_req_t *req)
{
    char timebuf[24] = "--";
    time_t now = time(NULL);

    if (now > (time_t)TIME_VALID_THRESHOLD) {
        struct tm tm;
        localtime_r(&now, &tm);
        strftime(timebuf, sizeof(timebuf), "%Y-%m-%d %H:%M:%S", &tm);
    }

    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);

    char json[384];
    snprintf(json, sizeof(json),
             "{\"manual\":%s,\"clock\":%s,\"ticks\":%u,\"wifi\":\"%s\","
             "\"time\":\"%s\",\"ip\":\"%s\",\"font\":\"%s\","
             "\"mac\":\"%02X:%02X:%02X:%02X:%02X:%02X\","
             "\"heap\":%u,\"uptime\":%u}",
             app_manual_mode() ? "true" : "false",
             clock_running() ? "true" : "false",
             (unsigned)clock_ticks(),
             wifi_prov_state_str(wifi_prov_state()), timebuf, wifi_prov_ip(),
             clock_font_name(clock_font()),
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5],
             (unsigned)esp_get_free_heap_size(),
             (unsigned)(esp_timer_get_time() / 1000000));

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Connection", "close");
    return httpd_resp_sendstr(req, json);
}

esp_err_t app_http_start(void)
{
    httpd_handle_t server = wifi_prov_httpd();

    if (server == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    static const httpd_uri_t uri_push = {
        .uri = "/api/push", .method = HTTP_POST, .handler = push_post,
    };
    static const httpd_uri_t uri_control = {
        .uri = "/api/control", .method = HTTP_POST, .handler = control_post,
    };
    static const httpd_uri_t uri_status = {
        .uri = "/api/status", .method = HTTP_GET, .handler = api_status_get,
    };
    static const httpd_uri_t uri_font = {
        .uri = "/api/font", .method = HTTP_POST, .handler = font_post,
    };

    esp_err_t err = httpd_register_uri_handler(server, &uri_push);
    if (err == ESP_OK) {
        err = httpd_register_uri_handler(server, &uri_control);
    }
    if (err == ESP_OK) {
        err = httpd_register_uri_handler(server, &uri_status);
    }
    if (err == ESP_OK) {
        err = httpd_register_uri_handler(server, &uri_font);
    }
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "display API ready");
    }
    return err;
}