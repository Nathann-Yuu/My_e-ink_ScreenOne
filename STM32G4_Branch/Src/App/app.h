/**
 * @file  app.h
 * @brief 应用层入口：初始化、开机 demo 与主循环钩子。
 */
#ifndef APP_H
#define APP_H

void app_init(void);      /* 面板 + 显示层初始化 */
void app_run(void);       /* 画 demo 并整屏刷新一次 */
void app_poll(void);      /* 主循环钩子：推进时钟页 */
void app_draw_demo(void); /* 只画 demo，不刷新 */

#endif /* APP_H */