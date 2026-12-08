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
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "linenoise/linenoise.h"
#include "nvs.h"
#include "nvs_flash.h"

#define AP_PASSWORD "screenone"
#define NVS_NAMESPACE "wifi_cfg"
#define TIME_VALID_THRESHOLD 1600000000LL /* 2020-09；用于判断 SNTP 是否已对时 */

static const char *TAG = "wifi";

/* 由 CMake EMBED_FILES 打包的网页。 */
extern const uint8_t web_page_html_start[] asm("_binary_web_page_html_start");
extern const uint8_t web_page_html_end[] asm("_binary_web_page_html_end");

static volatile wifi_prov_state_t s_state = WIFI_PROV_IDLE;
static char s_ip[16] = "-";
static bool s_has_creds;
static char s_sta_ssid[33];
static char s_sta_pass[65];
static char s_ap_ssid[33];
static httpd_handle_t s_httpd;

/* 交互式配网：wifi_scan 后依次提示编号与密码。 */
enum console_mode {
    CONSOLE_NORMAL = 0,
    CONSOLE_PICK,
    CONSOLE_PASS,
};

static enum console_mode s_console_mode;
static bool s_scan_request;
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

static esp_err_t nvs_load(char *ssid, size_t ssid_len, char *pass, size_t pass_len)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);

    if (err != ESP_OK) {
        return err;
    }

    size_t len = ssid_len;
    err = nvs_get_str(handle, "ssid", ssid, &len);
    if (err == ESP_OK) {
        len = pass_len;
        if (nvs_get_str(handle, "pass", pass, &len) != ESP_OK) {
            pass[0] = '\0';
        }
    }
    nvs_close(handle);
    return err;
}

static esp_err_t nvs_save(const char *ssid, const char *pass)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);

    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_str(handle, "ssid", ssid);
    if (err == ESP_OK) {
        err = nvs_set_str(handle, "pass", pass);
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}

esp_err_t wifi_prov_scan(wifi_ap_record_t **records, uint16_t *count)
{
    if (records == NULL || count == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    wifi_scan_config_t scan = {0};
    esp_err_t err = esp_wifi_scan_start(&scan, true);

    if (err != ESP_OK) {
        return err;
    }

    uint16_t number = 0;
    err = esp_wifi_scan_get_ap_num(&number);
    if (err != ESP_OK) {
        return err;
    }
    if (number == 0) {
        *records = NULL;
        *count = 0;
        return ESP_OK;
    }

    wifi_ap_record_t *list = calloc(number, sizeof(*list));
    if (list == NULL) {
        return ESP_ERR_NO_MEM;
    }

    err = esp_wifi_scan_get_ap_records(&number, list);
    if (err != ESP_OK) {
        free(list);
        return err;
    }

    *records = list;
    *count = number;
    return ESP_OK;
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

    esp_err_t err = nvs_save(ssid, pass);
    if (err != ESP_OK) {
        return err;
    }

    strlcpy(s_sta_ssid, ssid, sizeof(s_sta_ssid));
    strlcpy(s_sta_pass, pass, sizeof(s_sta_pass));
    s_has_creds = true;

    wifi_config_t cfg = {0};
    memcpy(cfg.sta.ssid, ssid, strlen(ssid));
    memcpy(cfg.sta.password, pass, strlen(pass));
    cfg.sta.threshold.authmode = pass[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    cfg.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;

    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &cfg), TAG,
                        "set STA config");

    s_state = WIFI_PROV_CONNECTING;
    esp_wifi_disconnect();
    return esp_wifi_connect();
}

static void wifi_event_handler(void *arg, esp_event_base_t base,
                               int32_t id, void *data)
{
    if (base == WIFI_EVENT) {
        if (id == WIFI_EVENT_STA_START) {
            if (s_has_creds) {
                s_state = WIFI_PROV_CONNECTING;
                esp_wifi_connect();
            }
        } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
            wifi_event_sta_disconnected_t *event = data;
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
    esp_err_t ret = httpd_resp_send(req, buf, pos);
    free(buf);
    return ret;
}

static esp_err_t connect_post(httpd_req_t *req)
{
    char body[512];
    int total = req->content_len;

    if (total <= 0 || total >= (int)sizeof(body)) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad body");
    }

    int received = 0;
    while (received < total) {
        int r = httpd_req_recv(req, body + received, total - received);

        if (r <= 0) {
            if (r == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            return ESP_FAIL;
        }
        received += r;
    }
    body[received] = '\0';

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
    return httpd_resp_send(req, msg, HTTPD_RESP_USE_STRLEN);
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
    return httpd_resp_send(req, msg, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t start_httpd(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 12;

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

    httpd_register_uri_handler(s_httpd, &uri_root);
    httpd_register_uri_handler(s_httpd, &uri_scan);
    httpd_register_uri_handler(s_httpd, &uri_connect);
    httpd_register_uri_handler(s_httpd, &uri_status);
    return ESP_OK;
}

static int cmd_wifi_scan(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    s_scan_request = true;
    return 0;
}

static int cmd_wifi_connect(int argc, char **argv)
{
    if (argc != 3) {
        printf("usage: wifi_connect <ssid> <password>\n");
        return 1;
    }

    esp_err_t err = wifi_prov_connect(argv[1], argv[2]);
    printf("%s\n", (err == ESP_OK) ? "connecting..."
                                   : esp_err_to_name(err));
    return (err == ESP_OK) ? 0 : 1;
}

static int cmd_wifi_status(int argc, char **argv)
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
    printf("state : %s\nip    : %s\ntime  : %s\n",
           wifi_prov_state_str(s_state), s_ip, timebuf);
    return 0;
}

static void console_scan_and_select(void)
{
    free(s_scan_list);
    s_scan_list = NULL;
    s_scan_count = 0;

    printf("Scanning...\n");
    esp_err_t err = wifi_prov_scan(&s_scan_list, &s_scan_count);
    if (err != ESP_OK) {
        printf("scan failed: %s\n", esp_err_to_name(err));
        return;
    }
    if (s_scan_count == 0) {
        printf("no networks found\n");
        return;
    }

    printf(" #  RSSI  AUTH  SSID\n");
    for (uint16_t i = 0; i < s_scan_count; i++) {
        printf("%2u %5d %5d  %s\n", i, s_scan_list[i].rssi,
               s_scan_list[i].authmode,
               (const char *)s_scan_list[i].ssid);
    }
    printf("Enter network number (q to cancel):\n");
    s_console_mode = CONSOLE_PICK;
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

    esp_console_register_help_command();

    esp_console_cmd_t cmd_scan = {
        .command = "wifi_scan",
        .help = "Scan networks, then choose by index",
        .func = cmd_wifi_scan,
    };
    esp_console_cmd_t cmd_connect = {
        .command = "wifi_connect",
        .help = "wifi_connect <ssid> <password>",
        .func = cmd_wifi_connect,
    };
    esp_console_cmd_t cmd_status = {
        .command = "wifi_status",
        .help = "Show Wi-Fi and time status",
        .func = cmd_wifi_status,
    };
    esp_console_cmd_register(&cmd_scan);
    esp_console_cmd_register(&cmd_connect);
    esp_console_cmd_register(&cmd_status);

    printf("Commands: wifi_scan, wifi_connect, wifi_status\n");

    for (;;) {
        const char *prompt = "screenone> ";

        if (s_console_mode == CONSOLE_PICK) {
            prompt = "network #: ";
        } else if (s_console_mode == CONSOLE_PASS) {
            prompt = "password: ";
        }

        char *line = linenoise(prompt);
        if (line == NULL) {
            if (s_console_mode != CONSOLE_NORMAL) {
                printf("cancelled\n");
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
                printf("Unrecognized command\n");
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
                s_console_mode = CONSOLE_NORMAL;
            } else {
                char *end = NULL;
                long idx = strtol(line, &end, 10);

                if (end == line || *end != '\0' || idx < 0 ||
                    idx >= (long)s_scan_count) {
                    printf("invalid selection (0..%u, q to cancel)\n",
                           s_scan_count ? s_scan_count - 1 : 0);
                } else {
                    strlcpy(s_pick_ssid,
                            (const char *)s_scan_list[idx].ssid,
                            sizeof(s_pick_ssid));
                    printf("selected: %s\n", s_pick_ssid);
                    s_console_mode = CONSOLE_PASS;
                }
            }
        } else {
            if (line[0] == '\0') {
                printf("empty password ignored; type 'open' for an open network\n");
                linenoiseFree(line);
                continue;
            }

            printf("\n");
            const char *pass = (strcasecmp(line, "open") == 0) ? "" : line;
            esp_err_t err = wifi_prov_connect(s_pick_ssid, pass);
            if (err == ESP_OK) {
                printf("connecting to \"%s\"...\n", s_pick_ssid);
            } else {
                printf("connect failed: %s\n", esp_err_to_name(err));
            }
            s_console_mode = CONSOLE_NORMAL;
        }

        linenoiseFree(line);

        if (s_scan_request) {
            s_scan_request = false;
            console_scan_and_select();
        }
    }
}

static void wifi_retry_task(void *arg)
{
    (void)arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(15000));
        if (s_has_creds && s_state == WIFI_PROV_FAILED) {
            ESP_LOGI(TAG, "retrying STA connection");
            s_state = WIFI_PROV_CONNECTING;
            esp_wifi_connect();
        }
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

    char ssid[33] = {0};
    char pass[65] = {0};
    if (nvs_load(ssid, sizeof(ssid), pass, sizeof(pass)) == ESP_OK &&
        ssid[0] != '\0') {
        strlcpy(s_sta_ssid, ssid, sizeof(s_sta_ssid));
        strlcpy(s_sta_pass, pass, sizeof(s_sta_pass));
        s_has_creds = true;

        wifi_config_t sta_cfg = {0};
        memcpy(sta_cfg.sta.ssid, ssid, strlen(ssid));
        memcpy(sta_cfg.sta.password, pass, strlen(pass));
        sta_cfg.sta.threshold.authmode =
            pass[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
        sta_cfg.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
        ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &sta_cfg),
                            TAG, "restore STA config");
    }

    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_APSTA), TAG, "set mode");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_AP, &ap_cfg), TAG,
                        "AP config");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "Wi-Fi start");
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

bool wifi_prov_connected(void)
{
    return s_state == WIFI_PROV_CONNECTED;
}

const char *wifi_prov_ip(void)
{
    return s_ip;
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