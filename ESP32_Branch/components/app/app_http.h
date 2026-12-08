#pragma once

#include "esp_err.h"

/* 在 wifi_prov 已启动的 HTTP 服务上注册显示相关 API：
 * POST /api/push     250x122 1bpp 位图（3904 字节）
 * POST /api/control  action=invert|partial|refresh|clear|clock
 * GET  /api/status   模式、时间、IP、堆等状态
 */
esp_err_t app_http_start(void);