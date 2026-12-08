#pragma once

#include <stdbool.h>

void app_run(void);

/* 手动画面模式：网页推送/清屏/反色时暂停时钟与配网页刷新，
 * 直到用户在网页上点“回到时钟”。 */
bool app_manual_mode(void);
void app_enter_manual(void);
void app_resume_display(void);