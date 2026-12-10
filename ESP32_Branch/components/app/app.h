#pragma once

#include <stdbool.h>

void app_run(void);

/* 手动画面模式：网页推送/清屏/反色时暂停时钟与配网页刷新，
 * 直到用户在网页上点“恢复显示页”。 */
bool app_manual_mode(void);
void app_enter_manual(void);
void app_resume_display(void);

/* 请求立即重新对时（网页“立即对时”与串口 sync 共用）。 */
void app_request_time_sync(void);