/**
 * @file  wifi_prov.h
 * @brief Wi-Fi 配网：SoftAP 网页配置 + 串口命令，凭据保存在 NVS。
 *
 * 设备启动后常驻 APSTA：
 * - AP 热点名 ScreenOne-XXXX（MAC 后两字节），密码 screenone；
 * - 浏览器打开 http://192.168.4.1 扫描并选择网络、输入密码；
 * - 或串口执行 help / status / wifi / scan / connect / nets / forget /
 *   boot / log / clock / countdown / sync；
 * 最多记住 8 组凭据；启动或掉线后扫描附近网络，连接列表里信号最强的
 * 那个，因此换场地后无需重新配网。
 */
#ifndef WIFI_PROV_H
#define WIFI_PROV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_http_server.h"
#include "esp_wifi_types.h"

#define WIFI_PROV_MAX_NETS 8

typedef enum {
    WIFI_PROV_IDLE = 0,   /* 未配置 */
    WIFI_PROV_CONNECTING, /* 正在连接 */
    WIFI_PROV_CONNECTED,  /* 已获取 IP */
    WIFI_PROV_FAILED,     /* 连接失败，等待重试 */
} wifi_prov_state_t;

/* 初始化 NVS / Wi-Fi / HTTP 服务 / 串口命令，并尝试用已保存的凭据连接。 */
esp_err_t wifi_prov_start(void);

/* 保存凭据（加入已保存列表）并连接指定网络（空密码表示开放网络）。 */
esp_err_t wifi_prov_connect(const char *ssid, const char *password);

/* 从已保存列表删除一个网络；不影响当前已建立的连接。 */
esp_err_t wifi_prov_forget(const char *ssid);

/* 已保存网络数量与第 index 个网络（按最近使用排序）；越界返回 NULL。 */
size_t wifi_prov_net_count(void);
const char *wifi_prov_net_ssid(size_t index);

/* 扫描附近网络；成功时 *records 由调用方 free()。 */
esp_err_t wifi_prov_scan(wifi_ap_record_t **records, uint16_t *count);

wifi_prov_state_t wifi_prov_state(void);
const char *wifi_prov_state_str(wifi_prov_state_t state);
bool wifi_prov_connected(void);
/* 当前 STA IP；未连接时返回 "-"。 */
const char *wifi_prov_ip(void);
/* 当前正在连接/已连接的目标网络 SSID；尚未选网时返回 "-"。 */
const char *wifi_prov_sta_ssid(void);

/* 已启动的 HTTP 服务句柄，供其它组件注册额外 API。 */
httpd_handle_t wifi_prov_httpd(void);

/* 配网热点信息（用于状态页显示）。 */
const char *wifi_prov_ap_ssid(void);
const char *wifi_prov_ap_password(void);

/* 由 app 层注入：串口 clock 命令控制时钟页（stop=1 停止）。
 * 返回 0 成功，负数表示当前无法切换（例如尚未对时）。 */
void wifi_prov_set_clock_control(int (*fn)(int stop));

/* 由 app 层注入：串口 countdown 命令切换显示页。
 * mode 0=时钟、1=倒计时、2=循环（与 display_mode_t 对应）；
 * 倒计时目标时间仍由网页设置。返回 0 成功，负数表示无法切换。 */
void wifi_prov_set_countdown_control(int (*fn)(int mode));

/* 由 app 层注入：串口 sync 命令请求立即重新 SNTP 对时。 */
void wifi_prov_set_time_sync_control(void (*fn)(void));

#endif /* WIFI_PROV_H */