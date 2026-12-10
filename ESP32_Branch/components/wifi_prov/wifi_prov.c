/**
 * @file  wifi_prov.c
 * @brief Wi-Fi 配网实现：APSTA、HTTP 配置页、串口命令与 NVS 凭据。
 */
#include "wifi_prov.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include "sdkconfig.h"
#include "soc/soc_caps.h"

#include "driver/uart.h"
#include "driver/uart_vfs.h"
#include "esp_check.h"
#include "esp_console.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "linenoise/linenoise.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "epd.h"
#include "epd_gfx.h"

#define AP_PASSWORD "screenone"
#define NVS_NAMESPACE "wifi_cfg"
#define WIFI_MAX_NETS WIFI_PROV_MAX_NETS
#define TIME_VALID_THRESHOLD 1600000000LL /* 2020-09；用于判断 SNTP 是否已对时 */
#define PASSWORD_TIMEOUT_MS (180 * 1000)  /* 串口手输密码留足 3 分钟 */

static const char *TAG = "wifi";

/* 由 CMake EMBED_FILES 打包的网页。 */
extern const uint8_t web_page_html_start[] asm("_binary_web_page_html_start");
extern const uint8_t web_page_html_end[] asm("_binary_web_page_html_end");

static volatile wifi_prov_state_t s_state = WIFI_PROV_IDLE;
static char s_ip[16] = "-";
static char s_sta_ssid[33];
static char s_ap_ssid[33];
static httpd_handle_t s_httpd;
static volatile bool s_scanning;
static SemaphoreHandle_t s_scan_lock;
static int (*s_clock_control)(int stop);
static int (*s_countdown_control)(int mode);
static void (*s_time_sync_control)(void);

/* 已保存网络：越靠前越优先（用户最近配过/切换过的网络在前）。 */
typedef struct {
    char ssid[33];
    char pass[65];
} wifi_cred_t;

static wifi_cred_t s_nets[WIFI_MAX_NETS];
static size_t s_net_count;

/* 交互式配网：wifi 命令扫描后依次提示编号与密码。 */
enum console_mode {
    CONSOLE_NORMAL = 0,
    CONSOLE_PICK,
    CONSOLE_PASS,
};

static enum console_mode s_console_mode;
static wifi_ap_record_t *s_scan_list;
static uint16_t s_scan_count;
static char s_pick_ssid[33];

static void url_decode(char *s)
{
    char *out = s;

    for (char *p = s; *p != '\0'; p++) {
        if (*p == '+') {
            *out++ = ' ';
        } else if (*p == '%' && isxdigit((unsigned char)p[1]) &&
                   isxdigit((unsigned char)p[2])) {
            char hex[3] = {p[1], p[2], '\0'};
            *out++ = (char)strtol(hex, NULL, 16);
            p += 2;
        } else {
            *out++ = *p;
        }
    }
    *out = '\0';
}

static bool form_value(const char *body, const char *key, char *out, size_t cap)
{
    size_t key_len = strlen(key);
    const char *p = body;

    while (*p != '\0') {
        const char *amp = strchr(p, '&');
        size_t seg = amp ? (size_t)(amp - p) : strlen(p);

        if (seg > key_len && strncmp(p, key, key_len) == 0 &&
            p[key_len] == '=') {
            char tmp[192];
            size_t len = seg - key_len - 1;

            if (len >= sizeof(tmp)) {
                len = sizeof(tmp) - 1;
            }
            memcpy(tmp, p + key_len + 1, len);
            tmp[len] = '\0';
            url_decode(tmp);
            strlcpy(out, tmp, cap);
            return true;
        }
        if (amp == NULL) {
            break;
        }
        p = amp + 1;
    }
    return false;
}

static size_t json_escape(char *dst, size_t cap, const char *src)
{
    size_t out = 0;

    for (; *src != '\0' && out + 7 < cap; src++) {
        unsigned char c = (unsigned char)*src;

        if (c == '"' || c == '\\') {
            dst[out++] = '\\';
            dst[out++] = (char)c;
        } else if (c < 0x20) {
            out += (size_t)snprintf(dst + out, cap - out, "\\u%04x", c);
        } else {
            dst[out++] = (char)c;
        }
    }
    dst[out] = '\0';
    return out;
}

static bool cred_find(const char *ssid, size_t *index)
{
    for (size_t i = 0; i < s_net_count; i++) {
        if (strcmp(s_nets[i].ssid, ssid) == 0) {
            *index = i;
            return true;
        }
    }
    return false;
}

static void cred_move_to_front(size_t index)
{
    wifi_cred_t tmp = s_nets[index];

    for (size_t i = index; i > 0; i--) {
        s_nets[i] = s_nets[i - 1];
    }
    s_nets[0] = tmp;
}

/* 新网络插到最前；已存在的更新密码并提为最近使用；满了丢弃最久未用的。 */
static void cred_upsert(const char *ssid, const char *pass)
{
    size_t index;

    if (cred_find(ssid, &index)) {
        strlcpy(s_nets[index].pass, pass, sizeof(s_nets[index].pass));
        cred_move_to_front(index);
        return;
    }

    if (s_net_count < WIFI_MAX_NETS) {
        s_net_count++;
    }
    index = s_net_count - 1;
    memset(&s_nets[index], 0, sizeof(s_nets[index]));
    strlcpy(s_nets[index].ssid, ssid, sizeof(s_nets[index].ssid));
    strlcpy(s_nets[index].pass, pass, sizeof(s_nets[index].pass));
    cred_move_to_front(index);
}

static bool cred_forget(const char *ssid)
{
    size_t index;

    if (!cred_find(ssid, &index)) {
        return false;
    }
    for (size_t i = index + 1; i < s_net_count; i++) {
        s_nets[i - 1] = s_nets[i];
    }
    s_net_count--;
    memset(&s_nets[s_net_count], 0, sizeof(s_nets[0]));
    return true;
}

static esp_err_t creds_save(void)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);

    if (err != ESP_OK) {
        return err;
    }

    if (s_net_count == 0U) {
        err = nvs_erase_key(handle, "list");
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            err = ESP_OK;
        }
    } else {
        err = nvs_set_blob(handle, "list", s_nets,
                           s_net_count * sizeof(s_nets[0]));
    }

    /* 旧版单网络键在迁移后删除；否则全部忘记后下次启动又被迁移回来。 */
    if (err == ESP_OK) {
        esp_err_t e = nvs_erase_key(handle, "ssid");
        if (e != ESP_OK && e != ESP_ERR_NVS_NOT_FOUND) {
            err = e;
        }
    }
    if (err == ESP_OK) {
        esp_err_t e = nvs_erase_key(handle, "pass");
        if (e != ESP_OK && e != ESP_ERR_NVS_NOT_FOUND) {
            err = e;
        }
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}

static void creds_load(void)
{
    nvs_handle_t handle;
    s_net_count = 0;

    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return;
    }

    size_t len = sizeof(s_nets);
    esp_err_t err = nvs_get_blob(handle, "list", s_nets, &len);

    if (err == ESP_OK) {
        size_t count = len / sizeof(s_nets[0]);

        s_net_count = (count > WIFI_MAX_NETS) ? WIFI_MAX_NETS : count;
        nvs_close(handle);
        return;
    }

    /* 旧固件只存一组 ssid/pass，首次升级时迁移进列表。 */
    char ssid[33] = {0};
    char pass[65] = {0};
    size_t slen = sizeof(ssid);

    if (nvs_get_str(handle, "ssid", ssid, &slen) == ESP_OK && ssid[0] != '\0') {
        size_t plen = sizeof(pass);

        if (nvs_get_str(handle, "pass", pass, &plen) != ESP_OK) {
            pass[0] = '\0';
        }
        strlcpy(s_nets[0].ssid, ssid, sizeof(s_nets[0].ssid));
        strlcpy(s_nets[0].pass, pass, sizeof(s_nets[0].pass));
        s_net_count = 1;
        nvs_close(handle);
        creds_save();
        return;
    }

    nvs_close(handle);
}

esp_err_t wifi_prov_scan(wifi_ap_record_t **records, uint16_t *count)
{
    if (records == NULL || count == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /* 网页/串口扫描与后台重连任务可能同时发起扫描，串行化避免抢结果。 */
    if (s_scan_lock != NULL &&
        xSemaphoreTake(s_scan_lock, pdMS_TO_TICKS(10000)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    wifi_ap_record_t *list = NULL;
    uint16_t number = 0;
    esp_err_t err;

    wifi_scan_config_t scan = {0};
    s_scanning = true;
    err = esp_wifi_scan_start(&scan, true);
    s_scanning = false;
    if (err != ESP_OK) {
        goto out;
    }

    err = esp_wifi_scan_get_ap_num(&number);
    if (err != ESP_OK) {
        goto out;
    }
    if (number == 0) {
        *records = NULL;
        *count = 0;
        goto out;
    }

    list = calloc(number, sizeof(*list));
    if (list == NULL) {
        err = ESP_ERR_NO_MEM;
        goto out;
    }

    err = esp_wifi_scan_get_ap_records(&number, list);
    if (err != ESP_OK) {
        free(list);
        goto out;
    }

    /* 同一 SSID 往往有多个 BSSID（mesh、多个路由节点），电脑/手机会合并
     * 成一条；这里保留信号最强的那个，避免网页下拉框出现重复项。 */
    uint16_t unique = 0;
    for (uint16_t i = 0; i < number; i++) {
        bool merged = false;

        for (uint16_t j = 0; j < unique; j++) {
            if (strcmp((const char *)list[i].ssid,
                       (const char *)list[j].ssid) == 0) {
                if (list[i].rssi > list[j].rssi) {
                    list[j] = list[i];
                }
                merged = true;
                break;
            }
        }
        if (!merged) {
            if (unique != i) {
                list[unique] = list[i];
            }
            unique++;
        }
    }
    number = unique;

    *records = list;
    *count = number;

out:
    if (s_scan_lock != NULL) {
        xSemaphoreGive(s_scan_lock);
    }
    return err;
}

static esp_err_t sta_apply_and_connect(const char *ssid, const char *pass)
{
    wifi_config_t cfg = {0};

    memcpy(cfg.sta.ssid, ssid, strlen(ssid));
    memcpy(cfg.sta.password, pass, strlen(pass));
    cfg.sta.threshold.authmode = pass[0] ? WIFI_AUTH_WPA_PSK
                                         : WIFI_AUTH_OPEN;
    cfg.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;

    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    if (err != ESP_OK) {
        return err;
    }

    strlcpy(s_sta_ssid, ssid, sizeof(s_sta_ssid));
    s_state = WIFI_PROV_CONNECTING;
    esp_wifi_disconnect();
    err = esp_wifi_connect();
    if (err != ESP_OK) {
        s_state = WIFI_PROV_FAILED;
    }
    return err;
}

esp_err_t wifi_prov_connect(const char *ssid, const char *password)
{
    if (ssid == NULL || ssid[0] == '\0' || strlen(ssid) > 32) {
        return ESP_ERR_INVALID_ARG;
    }

    const char *pass = (password != NULL) ? password : "";
    if (strlen(pass) > 64) {
        return ESP_ERR_INVALID_ARG;
    }

    cred_upsert(ssid, pass);
    esp_err_t err = creds_save();
    if (err != ESP_OK) {
        return err;
    }
    return sta_apply_and_connect(ssid, pass);
}

esp_err_t wifi_prov_forget(const char *ssid)
{
    if (ssid == NULL || ssid[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    if (!cred_forget(ssid)) {
        return ESP_ERR_NOT_FOUND;
    }
    return creds_save();
}

size_t wifi_prov_net_count(void)
{
    return s_net_count;
}

const char *wifi_prov_net_ssid(size_t index)
{
    return (index < s_net_count) ? s_nets[index].ssid : NULL;
}

/* 扫描附近热点，连接已保存列表里信号最强且当前可见的那个。
 * 返回 false 表示附近没有认识的网络（或扫描失败）。 */
static bool connect_best_visible(void)
{
    wifi_ap_record_t *records = NULL;
    uint16_t count = 0;

    if (wifi_prov_scan(&records, &count) != ESP_OK) {
        free(records);
        return false;
    }

    int best = -1;
    int best_rssi = -128;
    for (uint16_t i = 0; i < count; i++) {
        size_t index;

        if (!cred_find((const char *)records[i].ssid, &index)) {
            continue;
        }
        if (records[i].rssi > best_rssi) {
            best_rssi = records[i].rssi;
            best = (int)index;
        }
    }
    free(records);

    if (best < 0) {
        return false;
    }

    ESP_LOGI(TAG, "known AP \"%s\" visible (%d dBm), connecting",
             s_nets[best].ssid, best_rssi);
    sta_apply_and_connect(s_nets[best].ssid, s_nets[best].pass);
    return true;
}

static void wifi_event_handler(void *arg, esp_event_base_t base,
                               int32_t id, void *data)
{
    if (base == WIFI_EVENT) {
        if (id == WIFI_EVENT_STA_START) {
            /* 连接统一由 wifi_retry_task 扫描后发起，避免盲目直连上次的网络。 */
        } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
            wifi_event_sta_disconnected_t *event = data;

            /* ASSOC_LEAVE 是自己调用 esp_wifi_disconnect() 切换网络产生的，
             * 不代表连接失败，否则会把 CONNECTING 覆盖成 FAILED。 */
            if (event->reason == WIFI_REASON_ASSOC_LEAVE) {
                ESP_LOGD(TAG, "STA left old AP to switch");
                return;
            }
            strlcpy(s_ip, "-", sizeof(s_ip));
            s_state = WIFI_PROV_FAILED;
            ESP_LOGW(TAG, "STA disconnected, reason=%d", event->reason);
        } else if (id == WIFI_EVENT_AP_STACONNECTED) {
            ESP_LOGI(TAG, "device joined setup AP");
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&event->ip_info.ip));
        s_state = WIFI_PROV_CONNECTED;
        ESP_LOGI(TAG, "STA got IP %s", s_ip);
    }
}

static esp_err_t root_get(httpd_req_t *req)
{
    size_t len = (size_t)(web_page_html_end - web_page_html_start);

    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    /* keep-alive 未启用：必须明确告诉浏览器不要复用连接，否则下一次
     * 请求可能发到刚关闭的 socket 上，表现为页面卡在“连接中”。 */
    httpd_resp_set_hdr(req, "Connection", "close");
    return httpd_resp_send(req, (const char *)web_page_html_start, len);
}

static esp_err_t scan_get(httpd_req_t *req)
{
    wifi_ap_record_t *records = NULL;
    uint16_t count = 0;
    esp_err_t err = wifi_prov_scan(&records, &count);

    if (err != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "scan failed");
    }

    const size_t cap = 4096;
    char *buf = malloc(cap);
    if (buf == NULL) {
        free(records);
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "no memory");
    }

    size_t pos = 0;
    buf[pos++] = '[';
    for (uint16_t i = 0; i < count; i++) {
        char esc[200];
        char ssid[33];
        size_t len = strlen((const char *)records[i].ssid);

        if (len > 32) {
            len = 32;
        }
        memcpy(ssid, records[i].ssid, len);
        ssid[len] = '\0';
        json_escape(esc, sizeof(esc), ssid);

        int n = snprintf(buf + pos, cap - pos, "%s{\"ssid\":\"%s\","
                         "\"rssi\":%d,\"auth\":%d}",
                         (i == 0) ? "" : ",", esc, records[i].rssi,
                         records[i].authmode);
        if (n < 0 || (size_t)n >= cap - pos - 1) {
            break;
        }
        pos += (size_t)n;
    }
    buf[pos++] = ']';
    buf[pos] = '\0';
    free(records);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Connection", "close");
    esp_err_t ret = httpd_resp_send(req, buf, pos);
    free(buf);
    return ret;
}

static int read_body(httpd_req_t *req, char *body, size_t cap)
{
    int total = req->content_len;

    if (total <= 0 || total >= (int)cap) {
        return -1;
    }

    int received = 0;
    while (received < total) {
        int r = httpd_req_recv(req, body + received, total - received);

        if (r <= 0) {
            if (r == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            return -1;
        }
        received += r;
    }
    body[received] = '\0';
    return received;
}

static esp_err_t connect_post(httpd_req_t *req)
{
    char body[512];

    if (read_body(req, body, sizeof(body)) < 0) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad body");
    }

    char ssid[33] = {0};
    char pass[65] = {0};

    if (!form_value(body, "ssid", ssid, sizeof(ssid)) || ssid[0] == '\0') {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "missing ssid");
    }
    (void)form_value(body, "pass", pass, sizeof(pass));

    esp_err_t err = wifi_prov_connect(ssid, pass);
    if (err != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   esp_err_to_name(err));
    }

    char msg[160];
    snprintf(msg, sizeof(msg),
             "Connecting to \"%s\". This page keeps polling /status.", ssid);
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_set_hdr(req, "Connection", "close");
    return httpd_resp_send(req, msg, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t saved_get(httpd_req_t *req)
{
    const size_t cap = 2048;
    char *buf = malloc(cap);

    if (buf == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "no memory");
    }

    size_t pos = 0;
    buf[pos++] = '[';
    for (size_t i = 0; i < s_net_count; i++) {
        char esc[200];
        bool current = (s_state == WIFI_PROV_CONNECTED &&
                        strcmp(s_nets[i].ssid, s_sta_ssid) == 0);
        int n;

        json_escape(esc, sizeof(esc), s_nets[i].ssid);
        n = snprintf(buf + pos, cap - pos,
                     "%s{\"ssid\":\"%s\",\"current\":%s}",
                     (i == 0) ? "" : ",", esc, current ? "true" : "false");
        if (n < 0 || (size_t)n >= cap - pos - 1) {
            break;
        }
        pos += (size_t)n;
    }
    buf[pos++] = ']';
    buf[pos] = '\0';

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Connection", "close");
    esp_err_t ret = httpd_resp_send(req, buf, pos);
    free(buf);
    return ret;
}

static esp_err_t forget_post(httpd_req_t *req)
{
    char body[256];
    char ssid[33] = {0};

    if (read_body(req, body, sizeof(body)) < 0) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad body");
    }
    if (!form_value(body, "ssid", ssid, sizeof(ssid)) || ssid[0] == '\0') {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "missing ssid");
    }

    esp_err_t err = wifi_prov_forget(ssid);
    if (err == ESP_ERR_NOT_FOUND) {
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "not saved");
    }
    if (err != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   esp_err_to_name(err));
    }

    httpd_resp_set_type(req, "text/plain");
    httpd_resp_set_hdr(req, "Connection", "close");
    return httpd_resp_send(req, "removed", HTTPD_RESP_USE_STRLEN);
}

static esp_err_t status_get(httpd_req_t *req)
{
    char timebuf[24] = "--";
    time_t now = time(NULL);

    if (now > (time_t)TIME_VALID_THRESHOLD) {
        struct tm tm;
        localtime_r(&now, &tm);
        strftime(timebuf, sizeof(timebuf), "%Y-%m-%d %H:%M:%S", &tm);
    }

    char msg[160];
    snprintf(msg, sizeof(msg), "state=%s ip=%s time=%s",
             wifi_prov_state_str(s_state), s_ip, timebuf);
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_set_hdr(req, "Connection", "close");
    return httpd_resp_send(req, msg, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t start_httpd(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 12;
    config.lru_purge_enable = true;

    esp_err_t err = httpd_start(&s_httpd, &config);
    if (err != ESP_OK) {
        return err;
    }

    static const httpd_uri_t uri_root = {
        .uri = "/", .method = HTTP_GET, .handler = root_get,
    };
    static const httpd_uri_t uri_scan = {
        .uri = "/scan", .method = HTTP_GET, .handler = scan_get,
    };
    static const httpd_uri_t uri_connect = {
        .uri = "/connect", .method = HTTP_POST, .handler = connect_post,
    };
    static const httpd_uri_t uri_status = {
        .uri = "/status", .method = HTTP_GET, .handler = status_get,
    };
    static const httpd_uri_t uri_saved = {
        .uri = "/saved", .method = HTTP_GET, .handler = saved_get,
    };
    static const httpd_uri_t uri_forget = {
        .uri = "/forget", .method = HTTP_POST, .handler = forget_post,
    };

    httpd_register_uri_handler(s_httpd, &uri_root);
    httpd_register_uri_handler(s_httpd, &uri_scan);
    httpd_register_uri_handler(s_httpd, &uri_connect);
    httpd_register_uri_handler(s_httpd, &uri_status);
    httpd_register_uri_handler(s_httpd, &uri_saved);
    httpd_register_uri_handler(s_httpd, &uri_forget);
    return ESP_OK;
}

/* ---------- 串口命令 ---------- */

typedef struct {
    const char *name;
    const char *args;
    const char *summary;
    const char *detail;
    int (*func)(int argc, char **argv);
} console_cmd_t;

static int cmd_help(int argc, char **argv);
static int cmd_status(int argc, char **argv);
static int cmd_wifi(int argc, char **argv);
static void console_scan_and_select(void);
static int cmd_scan(int argc, char **argv);
static int cmd_connect(int argc, char **argv);
static int cmd_nets(int argc, char **argv);
static int cmd_forget(int argc, char **argv);
static int cmd_boot(int argc, char **argv);
static int cmd_log(int argc, char **argv);
static int cmd_clock(int argc, char **argv);
static int cmd_countdown(int argc, char **argv);
static int cmd_sync(int argc, char **argv);
static int cmd_reboot(int argc, char **argv);

static const console_cmd_t s_cmds[] = {
    { "help", "[command]", "show this help, or details for one command", NULL, cmd_help },
    { "status", "", "device, Wi-Fi and panel summary", "One screenful: reset cause, uptime, heap, IP, RSSI, time.", cmd_status },
    { "wifi", "", "guided setup: scan, pick an AP, enter password", "The password is masked; the network is added to the saved list.", cmd_wifi },
    { "scan", "", "list nearby APs without changing the saved config", "Only prints the table; it does not touch NVS.", cmd_scan },
    { "connect", "<ssid> <pass|open>", "connect directly and save to NVS", "Use 'wifi' for SSIDs with spaces or a masked password prompt.", cmd_connect },
    { "nets", "", "list saved Wi-Fi networks", "Up to 8 networks are remembered; the device connects to the strongest one in range.", cmd_nets },
    { "forget", "<ssid>", "remove a saved network", "A live connection is kept; the network just won't be retried.", cmd_forget },
    { "boot", "", "why the device last restarted", "Prints the reset reason and a short advice line.", cmd_boot },
    { "log", "[off|error|warn|info|debug]", "view or set the runtime log level", "Debug output also needs CONFIG_LOG_MAXIMUM_LEVEL_DEBUG.", cmd_log },
    { "clock", "[stop]", "show the clock page, or stop it", "Stopping enters manual mode; 'clock' resumes the clock page.", cmd_clock },
    { "countdown", "[on|cycle|clock]", "switch to the off-work countdown page", "on = countdown only, cycle = clock/countdown rotation, clock = back to clock. The off-work time is set in the web console.", cmd_countdown },
    { "sync", "", "re-sync the clock over SNTP now", "The device also re-syncs every 15 minutes while Wi-Fi is connected.", cmd_sync },
    { "reboot", "", "restart the MCU", NULL, cmd_reboot },
    { "?", "", "alias for help", NULL, cmd_help },
};

static const char *log_level_name(esp_log_level_t level)
{
    switch (level) {
    case ESP_LOG_NONE:
        return "off";
    case ESP_LOG_ERROR:
        return "error";
    case ESP_LOG_WARN:
        return "warn";
    case ESP_LOG_INFO:
        return "info";
    case ESP_LOG_DEBUG:
        return "debug";
    case ESP_LOG_VERBOSE:
        return "verbose";
    default:
        return "unknown";
    }
}

static const char *reset_reason_str(esp_reset_reason_t reason)
{
    switch (reason) {
    case ESP_RST_POWERON:
        return "power-on";
    case ESP_RST_EXT:
        return "external pin";
    case ESP_RST_SW:
        return "software";
    case ESP_RST_PANIC:
        return "panic";
    case ESP_RST_INT_WDT:
        return "interrupt watchdog";
    case ESP_RST_TASK_WDT:
        return "task watchdog";
    case ESP_RST_WDT:
        return "other watchdog";
    case ESP_RST_DEEPSLEEP:
        return "deep-sleep wake";
    case ESP_RST_BROWNOUT:
        return "brownout";
    case ESP_RST_SDIO:
        return "SDIO";
    case ESP_RST_USB:
        return "USB";
    case ESP_RST_JTAG:
        return "JTAG";
    case ESP_RST_EFUSE:
        return "eFuse error";
    case ESP_RST_PWR_GLITCH:
        return "power glitch";
    case ESP_RST_CPU_LOCKUP:
        return "CPU lockup";
    default:
        return "unknown";
    }
}

static const char *reset_class(esp_reset_reason_t reason)
{
    switch (reason) {
    case ESP_RST_BROWNOUT:
    case ESP_RST_PWR_GLITCH:
        return "power";
    case ESP_RST_PANIC:
    case ESP_RST_CPU_LOCKUP:
    case ESP_RST_SW:
        return "software";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
        return "watchdog";
    default:
        return "normal";
    }
}

static int cmd_help(int argc, char **argv)
{
    if (argc >= 2) {
        for (size_t i = 0; i < sizeof(s_cmds) / sizeof(s_cmds[0]); i++) {
            if (strcasecmp(argv[1], s_cmds[i].name) == 0) {
                printf("%s %s\n  %s\n", s_cmds[i].name, s_cmds[i].args,
                       s_cmds[i].summary);
                if (s_cmds[i].detail != NULL) {
                    printf("  %s\n", s_cmds[i].detail);
                }
                return 0;
            }
        }
        printf("unknown command '%s' (type 'help')\n", argv[1]);
        return 1;
    }

    printf("ScreenOne serial console - type 'help <command>' for details\n");
    for (size_t i = 0; i < sizeof(s_cmds) / sizeof(s_cmds[0]); i++) {
        char usage[48];
        snprintf(usage, sizeof(usage), "%s %s", s_cmds[i].name,
                 s_cmds[i].args);
        printf("  %-34s %s\n", usage, s_cmds[i].summary);
    }
    return 0;
}

static int cmd_status(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    char timebuf[24] = "--";
    time_t now = time(NULL);
    if (now > (time_t)TIME_VALID_THRESHOLD) {
        struct tm tm;
        localtime_r(&now, &tm);
        strftime(timebuf, sizeof(timebuf), "%Y-%m-%d %H:%M:%S", &tm);
    }

    uint32_t up = (uint32_t)(esp_timer_get_time() / 1000000);
    uint32_t days = up / 86400U;
    uint32_t hours = (up % 86400U) / 3600U;
    uint32_t mins = (up % 3600U) / 60U;
    uint32_t secs = up % 60U;

    printf("ScreenOne ESP32  reset=%s  up=%lud %02lu:%02lu:%02lu  "
           "heap=%u KB (min %u KB)\n",
           reset_reason_str(esp_reset_reason()), (unsigned long)days,
           (unsigned long)hours, (unsigned long)mins, (unsigned long)secs,
           (unsigned)(esp_get_free_heap_size() / 1024U),
           (unsigned)(esp_get_minimum_free_heap_size() / 1024U));
    printf("panel  %ux%u (logical %ux%u)  rot=%u\n",
           (unsigned)epd_width(), (unsigned)epd_height(),
           (unsigned)epd_gfx_width(), (unsigned)epd_gfx_height(),
           (unsigned)epd_gfx_rotation());

    wifi_ap_record_t ap;
    if (wifi_prov_state() == WIFI_PROV_CONNECTED &&
        esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        printf("wifi   connected  ssid=%s  ip=%s  rssi=%d dBm  ch=%u\n",
               (const char *)ap.ssid, wifi_prov_ip(), ap.rssi,
               (unsigned)ap.primary);
    } else {
        printf("wifi   %s  ip=%s\n", wifi_prov_state_str(wifi_prov_state()),
               wifi_prov_ip());
    }
    printf("ap     %s  http://192.168.4.1\n", wifi_prov_ap_ssid());
    printf("time   %s\n", timebuf);
    return 0;
}

static int cmd_boot(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    esp_reset_reason_t reason = esp_reset_reason();

    printf("last reset : %s\n", reset_reason_str(reason));
    printf("class      : %s\n", reset_class(reason));
    printf("min heap   : %u KB\n",
           (unsigned)(esp_get_minimum_free_heap_size() / 1024U));
    if (reason == ESP_RST_BROWNOUT || reason == ESP_RST_PWR_GLITCH) {
        printf("advice     : check the 3.3V rail and USB cable under Wi-Fi TX load\n");
    } else if (reason == ESP_RST_PANIC || reason == ESP_RST_CPU_LOCKUP) {
        printf("advice     : run 'log debug', reset, and capture the backtrace\n");
    }
    return 0;
}

static int cmd_log(int argc, char **argv)
{
    static esp_log_level_t s_level = ESP_LOG_INFO;

    if (argc < 2) {
        printf("log level: %s\n", log_level_name(s_level));
        return 0;
    }

    esp_log_level_t level;
    if (strcasecmp(argv[1], "off") == 0) {
        level = ESP_LOG_NONE;
    } else if (strcasecmp(argv[1], "error") == 0) {
        level = ESP_LOG_ERROR;
    } else if (strcasecmp(argv[1], "warn") == 0) {
        level = ESP_LOG_WARN;
    } else if (strcasecmp(argv[1], "info") == 0) {
        level = ESP_LOG_INFO;
    } else if (strcasecmp(argv[1], "debug") == 0) {
        level = ESP_LOG_DEBUG;
    } else {
        printf("usage: log <off|error|warn|info|debug>\n");
        return 1;
    }

    esp_log_level_set("*", level);
    s_level = level;
    printf("OK: log level=%s\n", log_level_name(level));
    return 0;
}

static int cmd_clock(int argc, char **argv)
{
    int stop = (argc >= 2 && strcasecmp(argv[1], "stop") == 0);

    if (argc >= 2 && !stop) {
        printf("usage: clock [stop]\n");
        return 1;
    }
    if (s_clock_control == NULL) {
        printf("ERR: display layer not ready\n");
        return 1;
    }
    if (s_clock_control(stop) != 0) {
        printf("ERR: time not synced yet (connect Wi-Fi first)\n");
        return 1;
    }
    printf(stop ? "OK: clock stopped (manual mode; 'clock' resumes)\n"
                : "OK: clock page running\n");
    return 0;
}

static int cmd_countdown(int argc, char **argv)
{
    int mode;

    if (argc < 2 || strcasecmp(argv[1], "on") == 0) {
        mode = 1; /* 只显示倒计时 */
    } else if (strcasecmp(argv[1], "cycle") == 0) {
        mode = 2; /* 时钟 / 倒计时循环 */
    } else if (strcasecmp(argv[1], "clock") == 0 ||
               strcasecmp(argv[1], "off") == 0) {
        mode = 0; /* 回到时钟 */
    } else {
        printf("usage: countdown [on|cycle|clock]\n");
        return 1;
    }

    if (s_countdown_control == NULL) {
        printf("ERR: display layer not ready\n");
        return 1;
    }
    if (s_countdown_control(mode) != 0) {
        printf("ERR: time not synced yet (connect Wi-Fi first)\n");
        return 1;
    }
    printf("OK: %s page\n", mode == 0   ? "clock"
                            : mode == 2 ? "clock/countdown cycle"
                                        : "countdown");
    return 0;
}

static int cmd_sync(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    if (s_time_sync_control == NULL) {
        printf("ERR: time sync not ready\n");
        return 1;
    }
    s_time_sync_control();
    printf("OK: time sync requested\n");
    return 0;
}

static int cmd_reboot(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    printf("rebooting...\n");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(50));
    esp_restart();
    return 0;
}

static void print_scan_table(wifi_ap_record_t *records, uint16_t count)
{
    printf(" #  RSSI  AUTH  SSID\n");
    for (uint16_t i = 0; i < count; i++) {
        printf("%2u %5d %5d  %s\n", i, records[i].rssi,
               records[i].authmode, (const char *)records[i].ssid);
    }
}

static int cmd_scan(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    wifi_ap_record_t *records = NULL;
    uint16_t count = 0;

    printf("scanning ... (about 3 s)\n");
    esp_err_t err = wifi_prov_scan(&records, &count);
    if (err != ESP_OK) {
        printf("ERR: scan failed: %s\n", esp_err_to_name(err));
        return 1;
    }
    if (count == 0) {
        printf("no networks found\n");
        free(records);
        return 0;
    }
    print_scan_table(records, count);
    free(records);
    return 0;
}

static int cmd_connect(int argc, char **argv)
{
    if (argc < 3) {
        printf("usage: connect <ssid> <pass|open>\n");
        return 1;
    }

    char pass[65] = {0};
    size_t used = 0;
    for (int i = 2; i < argc && used < sizeof(pass) - 1U; i++) {
        size_t len = strlen(argv[i]);
        if (i > 2) {
            pass[used++] = ' ';
        }
        if (len > sizeof(pass) - 1U - used) {
            len = sizeof(pass) - 1U - used;
        }
        memcpy(pass + used, argv[i], len);
        used += len;
    }
    pass[used] = '\0';

    const char *password = (strcasecmp(pass, "open") == 0) ? "" : pass;
    esp_err_t err = wifi_prov_connect(argv[1], password);
    printf("%s\n", err == ESP_OK ? "connecting..." : esp_err_to_name(err));
    return (err == ESP_OK) ? 0 : 1;
}

static int cmd_nets(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    if (s_net_count == 0) {
        printf("no saved networks (run 'wifi' to add one)\n");
        return 0;
    }

    printf(" #  SSID\n");
    for (size_t i = 0; i < s_net_count; i++) {
        const char *mark = (s_sta_ssid[0] != '\0' &&
                            strcmp(s_nets[i].ssid, s_sta_ssid) == 0)
                               ? " *" : "";
        printf("%2u  %s%s\n", (unsigned)i, s_nets[i].ssid, mark);
    }
    printf("(* = current target; connects to the strongest saved AP in range)\n");
    return 0;
}

static int cmd_forget(int argc, char **argv)
{
    if (argc < 2) {
        printf("usage: forget <ssid>\n");
        return 1;
    }

    char ssid[33] = {0};
    size_t used = 0;
    for (int i = 1; i < argc && used < sizeof(ssid) - 1U; i++) {
        size_t len = strlen(argv[i]);
        if (i > 1) {
            ssid[used++] = ' ';
        }
        if (len > sizeof(ssid) - 1U - used) {
            len = sizeof(ssid) - 1U - used;
        }
        memcpy(ssid + used, argv[i], len);
        used += len;
    }
    ssid[used] = '\0';

    esp_err_t err = wifi_prov_forget(ssid);
    if (err == ESP_ERR_NOT_FOUND) {
        printf("ERR: \"%s\" is not saved\n", ssid);
        return 1;
    }
    if (err != ESP_OK) {
        printf("ERR: %s\n", esp_err_to_name(err));
        return 1;
    }
    printf("OK: removed \"%s\"\n", ssid);
    return 0;
}

static void console_scan_and_select(void)
{
    free(s_scan_list);
    s_scan_list = NULL;
    s_scan_count = 0;

    printf("scanning ... (about 3 s)\n");
    esp_err_t err = wifi_prov_scan(&s_scan_list, &s_scan_count);
    if (err != ESP_OK) {
        printf("ERR: scan failed: %s\n", esp_err_to_name(err));
        return;
    }
    if (s_scan_count == 0) {
        printf("no networks found\n");
        return;
    }

    print_scan_table(s_scan_list, s_scan_count);
    s_console_mode = CONSOLE_PICK;
}

static int cmd_wifi(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    console_scan_and_select();
    return 0;
}

/* 遮蔽读密码：直接读 UART 字节（linenoise 不提供掩码输入）。 */
static int read_password(char *buf, size_t cap)
{
    size_t n = 0;
    int64_t deadline = esp_timer_get_time() +
                       (int64_t)PASSWORD_TIMEOUT_MS * 1000;

    printf("password: ");
    fflush(stdout);
    uart_flush_input(CONFIG_ESP_CONSOLE_UART_NUM);

    for (;;) {
        uint8_t c;

        if (esp_timer_get_time() >= deadline) {
            printf("\npassword input timed out (%d s); "
                   "type 'wifi' to try again\n",
                   PASSWORD_TIMEOUT_MS / 1000);
            buf[0] = '\0';
            return -2;
        }
        if (uart_read_bytes(CONFIG_ESP_CONSOLE_UART_NUM, &c, 1,
                            pdMS_TO_TICKS(500)) != 1) {
            continue;
        }
        if (c == 0x03) { /* Ctrl-C */
            printf("\n");
            buf[0] = '\0';
            return -1;
        }
        if (c == '\r' || c == '\n') {
            printf("\n");
            buf[n] = '\0';
            return (int)n;
        }
        if (c == 0x7f || c == 0x08) {
            if (n > 0) {
                n--;
                printf("\b \b");
                fflush(stdout);
            }
            continue;
        }
        if (c == 0x1b) { /* 吞掉方向键等转义序列 */
            uint8_t seq[2];
            uart_read_bytes(CONFIG_ESP_CONSOLE_UART_NUM, seq, sizeof(seq),
                            pdMS_TO_TICKS(10));
            continue;
        }
        if (c >= 0x20 && c <= 0x7e && n + 1U < cap) {
            buf[n++] = (char)c;
            printf("*");
            fflush(stdout);
        }
    }
}

static void console_task(void *arg)
{
    (void)arg;

    fflush(stdout);
    fsync(fileno(stdout));

    uart_vfs_dev_port_set_rx_line_endings(CONFIG_ESP_CONSOLE_UART_NUM,
                                          ESP_LINE_ENDINGS_CR);
    uart_vfs_dev_port_set_tx_line_endings(CONFIG_ESP_CONSOLE_UART_NUM,
                                          ESP_LINE_ENDINGS_CRLF);

    const uart_config_t uart_cfg = {
        .baud_rate = CONFIG_ESP_CONSOLE_UART_BAUDRATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
#if SOC_UART_SUPPORT_REF_TICK
        .source_clk = UART_SCLK_REF_TICK,
#elif SOC_UART_SUPPORT_XTAL_CLK
        .source_clk = UART_SCLK_XTAL,
#endif
    };
    ESP_ERROR_CHECK(uart_driver_install(CONFIG_ESP_CONSOLE_UART_NUM, 1024, 0,
                                        0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(CONFIG_ESP_CONSOLE_UART_NUM,
                                      &uart_cfg));
    uart_vfs_dev_use_driver(CONFIG_ESP_CONSOLE_UART_NUM);
    setvbuf(stdin, NULL, _IONBF, 0);

    esp_console_config_t console_cfg = {
        .max_cmdline_args = 16,
        .max_cmdline_length = 256,
    };
    ESP_ERROR_CHECK(esp_console_init(&console_cfg));

    linenoiseSetMultiLine(1);
    linenoiseSetCompletionCallback(&esp_console_get_completion);
    linenoiseSetHintsCallback((linenoiseHintsCallback *)
                              &esp_console_get_hint);
    linenoiseHistorySetMaxLen(50);
    linenoiseSetMaxLineLen(console_cfg.max_cmdline_length);
    linenoiseAllowEmpty(true);

    /* 终端不支持 ANSI 时退回逐行输入，避免等待光标位置应答。 */
    if (linenoiseProbe() != 0) {
        linenoiseSetDumbMode(1);
    }

    esp_console_deregister_help_command();
    for (size_t i = 0; i < sizeof(s_cmds) / sizeof(s_cmds[0]); i++) {
        esp_console_cmd_t cmd = {
            .command = s_cmds[i].name,
            .help = s_cmds[i].summary,
            .func = s_cmds[i].func,
        };
        esp_err_t err = esp_console_cmd_register(&cmd);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "register %s: %s", s_cmds[i].name,
                     esp_err_to_name(err));
        }
    }

    printf("Type 'help' for commands.\n");

    for (;;) {
        if (s_console_mode == CONSOLE_PASS) {
            char pass[65];
            int n = read_password(pass, sizeof(pass));

            if (n == -2) {
                s_console_mode = CONSOLE_NORMAL;
                continue;
            }
            if (n < 0) {
                printf("cancelled\n");
                s_console_mode = CONSOLE_NORMAL;
                continue;
            }
            if (n == 0) {
                printf("empty password ignored; type 'open' for an open network\n");
                continue;
            }

            const char *p = (strcasecmp(pass, "open") == 0) ? "" : pass;
            esp_err_t err = wifi_prov_connect(s_pick_ssid, p);
            printf("%s\n", err == ESP_OK ? "connecting..."
                                         : esp_err_to_name(err));
            s_console_mode = CONSOLE_NORMAL;
            continue;
        }

        const char *prompt = "screenone> ";
        if (s_console_mode == CONSOLE_PICK) {
            prompt = "select ap # (q to cancel): ";
        }

        char *line = linenoise(prompt);
        if (line == NULL) {
            if (s_console_mode != CONSOLE_NORMAL) {
                printf("cancelled\n");
                free(s_scan_list);
                s_scan_list = NULL;
                s_scan_count = 0;
                s_console_mode = CONSOLE_NORMAL;
            }
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        if (s_console_mode == CONSOLE_NORMAL) {
            if (line[0] != '\0') {
                linenoiseHistoryAdd(line);
            }
            /* 命令名不区分大小写，参数（SSID/密码）保持原样。 */
            for (char *c = line; *c != '\0' && !isspace((unsigned char)*c);
                 c++) {
                *c = (char)tolower((unsigned char)*c);
            }
            int ret = 0;
            esp_err_t err = esp_console_run(line, &ret);
            if (err == ESP_ERR_NOT_FOUND) {
                printf("Unrecognized command (type 'help')\n");
            } else if (err != ESP_OK && err != ESP_ERR_INVALID_ARG) {
                printf("error: %s\n", esp_err_to_name(err));
            } else if (err == ESP_OK && ret != 0) {
                printf("(exit %d)\n", ret);
            }
        } else if (s_console_mode == CONSOLE_PICK) {
            if (line[0] == '\0') {
                /* 终端可能额外送一个空行，忽略即可。 */
            } else if (strcasecmp(line, "q") == 0) {
                printf("cancelled\n");
                free(s_scan_list);
                s_scan_list = NULL;
                s_scan_count = 0;
                s_console_mode = CONSOLE_NORMAL;
            } else {
                char *end = NULL;
                long idx = strtol(line, &end, 10);

                if (end == line || *end != '\0' || idx < 0 ||
                    idx >= (long)s_scan_count) {
                    printf("invalid selection (0..%u, q to cancel)\n",
                           s_scan_count ? s_scan_count - 1U : 0U);
                } else {
                    strlcpy(s_pick_ssid,
                            (const char *)s_scan_list[idx].ssid,
                            sizeof(s_pick_ssid));
                    printf("target  : \"%s\"\n", s_pick_ssid);
                    free(s_scan_list);
                    s_scan_list = NULL;
                    s_scan_count = 0;
                    s_console_mode = CONSOLE_PASS;
                }
            }
        }

        linenoiseFree(line);
    }
}

static void wifi_retry_task(void *arg)
{
    (void)arg;
    size_t fallback = 0;

    /* 等 AP 起来后再做首次扫描选网。 */
    vTaskDelay(pdMS_TO_TICKS(1000));
    for (;;) {
        if (!s_scanning && s_net_count > 0 &&
            (s_state == WIFI_PROV_IDLE || s_state == WIFI_PROV_FAILED)) {
            if (connect_best_visible()) {
                fallback = 0;
            } else {
                /* 附近没有已保存的网络（或扫描失败）：轮流试列表里的，
                 * 也照顾隐藏 SSID；下一轮再扫描。 */
                if (fallback >= s_net_count) {
                    fallback = 0;
                }
                ESP_LOGI(TAG, "no known AP in range; trying \"%s\"",
                         s_nets[fallback].ssid);
                sta_apply_and_connect(s_nets[fallback].ssid,
                                      s_nets[fallback].pass);
                fallback = (fallback + 1) % s_net_count;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(15000));
    }
}

esp_err_t wifi_prov_start(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
        err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_RETURN_ON_ERROR(err, TAG, "NVS init");

    s_scan_lock = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_scan_lock != NULL, ESP_ERR_NO_MEM, TAG,
                        "scan lock");

    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif init");
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init_cfg), TAG, "Wi-Fi init");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT,
                        ESP_EVENT_ANY_ID, &wifi_event_handler, NULL),
                        TAG, "WIFI_EVENT handler");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT,
                        IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL),
                        TAG, "IP_EVENT handler");

    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(s_ap_ssid, sizeof(s_ap_ssid), "ScreenOne-%02X%02X",
             mac[4], mac[5]);

    wifi_config_t ap_cfg = {0};
    strlcpy((char *)ap_cfg.ap.ssid, s_ap_ssid, sizeof(ap_cfg.ap.ssid));
    ap_cfg.ap.ssid_len = strlen(s_ap_ssid);
    strlcpy((char *)ap_cfg.ap.password, AP_PASSWORD,
            sizeof(ap_cfg.ap.password));
    ap_cfg.ap.max_connection = 4;
    ap_cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;
    ap_cfg.ap.channel = 1;

    creds_load();
    if (s_net_count > 0) {
        ESP_LOGI(TAG, "%u saved network(s), will pick the strongest in range",
                 (unsigned)s_net_count);
    }

    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_APSTA), TAG, "set mode");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_AP, &ap_cfg), TAG,
                        "AP config");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "Wi-Fi start");
    /* APSTA + 网页轮询要求低延迟；modem sleep 会让每次请求多等一个
     * DTIM 周期，强制关闭（设备由 USB 供电，不以功耗为目标）。 */
    esp_wifi_set_ps(WIFI_PS_NONE);
    ESP_RETURN_ON_ERROR(start_httpd(), TAG, "HTTP server");

    xTaskCreate(console_task, "console", 6144, NULL, 3, NULL);
    xTaskCreate(wifi_retry_task, "wifi_retry", 3072, NULL, 3, NULL);

    ESP_LOGI(TAG, "setup AP: %s / %s, open http://192.168.4.1",
             s_ap_ssid, AP_PASSWORD);
    return ESP_OK;
}

wifi_prov_state_t wifi_prov_state(void)
{
    return s_state;
}

const char *wifi_prov_state_str(wifi_prov_state_t state)
{
    switch (state) {
    case WIFI_PROV_IDLE:
        return "idle";
    case WIFI_PROV_CONNECTING:
        return "connecting";
    case WIFI_PROV_CONNECTED:
        return "connected";
    case WIFI_PROV_FAILED:
        return "failed";
    default:
        return "unknown";
    }
}

void wifi_prov_set_clock_control(int (*fn)(int stop))
{
    s_clock_control = fn;
}

void wifi_prov_set_countdown_control(int (*fn)(int mode))
{
    s_countdown_control = fn;
}

void wifi_prov_set_time_sync_control(void (*fn)(void))
{
    s_time_sync_control = fn;
}

bool wifi_prov_connected(void)
{
    return s_state == WIFI_PROV_CONNECTED;
}

const char *wifi_prov_ip(void)
{
    return s_ip;
}

const char *wifi_prov_sta_ssid(void)
{
    return s_sta_ssid[0] != '\0' ? s_sta_ssid : "-";
}

httpd_handle_t wifi_prov_httpd(void)
{
    return s_httpd;
}

const char *wifi_prov_ap_ssid(void)
{
    return s_ap_ssid;
}

const char *wifi_prov_ap_password(void)
{
    return AP_PASSWORD;
}