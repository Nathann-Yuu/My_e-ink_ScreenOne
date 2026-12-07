/**
 * @file  main.c
 * @brief 程序入口：系统时钟、USB 虚拟串口、面板初始化和前后台主循环。
 *
 * 初始化顺序有依赖：USB 控制台先起来，便于面板初始化失败时仍有输出；
 * 面板 init 必须先于任何绘图命令。主循环里所有任务都是轮询式，没有 RTOS。
 */
#include "main.h"

#include "app.h"
#include "bsp_led.h"
#include "bsp_system.h"
#include "usb_console.h"

/**
 * @brief 前后台主循环。
 *
 * - usb_console_poll()：解析串口命令行，执行后立即返回；
 * - bsp_led_tick()：PC6 心跳灯 500 ms 翻转；
 * - app_poll()：时钟页分钟边界检查。
 *
 * 注意：刷屏命令会在 poll 内部阻塞 6 s 以上，这是有意为之——期间 USB
 * 中断仍然工作，但下一条命令要等刷新结束才会被处理。
 */
int main(void)
{
    bsp_led_init();
    bsp_system_init();

    usb_console_init();

    app_init();
    app_run();

    while (1) {
        usb_console_poll();
        bsp_led_tick();
        app_poll();
    }
}

/**
 * @brief 不可恢复错误的停机点：关中断并快闪 LED。
 */
void Error_Handler(void)
{
    __disable_irq();

    while (1) {
        bsp_led_toggle();
        for (volatile uint32_t i = 0U; i < 400000U; i++) {
        }
    }
}