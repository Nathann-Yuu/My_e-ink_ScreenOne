/**
 * @file  wifi_prov.h
 * @brief Wi-Fi 配网：SoftAP 网页配置 + 串口命令，凭据保存在 NVS。
 *
 * 设备启动后常驻 APSTA：
 * - AP 热点名 ScreenOne-XXXX（MAC 后两字节），密码 screenone；
 * - 浏览器打开 http://192.168.4.1 扫描并选择网络、输入密码；
 * - 或串口执行 help / status / wifi / scan / connect / boot / log / clock；
 * 连接成功后凭据写入 NVS，下次上电自动重连。
 */
#ifndef WIFI_PROV_H
#define WIFI_PROV_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_http_server.h"
#include "esp_wifi_types.h"

typedef enum {
    WIFI_PROV_IDLE = 0,   /* 未配置 */
    WIFI_PROV_CONNECTING, /* 正在连接 */
    WIFI_PROV_CONNECTED,  /* 已获取 IP */
    WIFI_PROV_FAILED,     /* 连接失败，等待重试 */
} wifi_prov_state_t;

/* 初始化 NVS / Wi-Fi / HTTP 服务 / 串口命令，并尝试用已保存的凭据连接。 */
esp_err_t wifi_prov_start(void);

/* 保存凭据并连接指定网络（空密码表示开放网络）。 */
esp_err_t wifi_prov_connect(const char *ssid, const char *password);

/* 扫描附近网络；成功时 *records 由调用方 free()。 */
esp_err_t wifi_prov_scan(wifi_ap_record_t **records, uint16_t *count);

wifi_prov_state_t wifi_prov_state(void);
const char *wifi_prov_state_str(wifi_prov_state_t state);
bool wifi_prov_connected(void);
/* 当前 STA IP；未连接时返回 "-"。 */
const char *wifi_prov_ip(void);
/* 已保存的目标网络 SSID；未配置时返回 "-"。 */
const char *wifi_prov_sta_ssid(void);

/* 已启动的 HTTP 服务句柄，供其它组件注册额外 API。 */
httpd_handle_t wifi_prov_httpd(void);

/* 配网热点信息（用于状态页显示）。 */
const char *wifi_prov_ap_ssid(void);
const char *wifi_prov_ap_password(void);

/* 由 app 层注入：串口 clock 命令控制时钟页（stop=1 停止）。
 * 返回 0 成功，负数表示当前无法切换（例如尚未对时）。 */
void wifi_prov_set_clock_control(int (*fn)(int stop));

#endif /* WIFI_PROV_H */