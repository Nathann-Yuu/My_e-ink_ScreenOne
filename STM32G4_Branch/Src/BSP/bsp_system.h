/**
 * @file  bsp_system.h
 * @brief 系统时基：毫秒/微秒延时与错误停机。
 */
#ifndef BSP_SYSTEM_H
#define BSP_SYSTEM_H

#include <stdint.h>

void bsp_system_init(void);     /* HAL + 170 MHz 时钟树 + DWT */
void bsp_delay_ms(uint32_t ms); /* SysTick 延时，依赖中断 */
void bsp_delay_us(uint32_t us); /* DWT 忙等延时 */
uint32_t bsp_millis(void);      /* 上电毫秒计数 */
void Error_Handler(void);       /* 致命错误：关中断并快闪 LED */

#endif /* BSP_SYSTEM_H */