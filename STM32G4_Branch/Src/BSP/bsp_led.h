/**
 * @file  bsp_led.h
 * @brief PC6 心跳灯控制（WeAct STM32G431 核心板）。
 */
#ifndef BSP_LED_H
#define BSP_LED_H

#include <stdint.h>

/* 心跳灯在 PC6，高电平点亮。 */
#define BSP_LED_ACTIVE_LOW 0

void bsp_led_init(void);
void bsp_led_set(uint8_t on);
void bsp_led_toggle(void);
uint8_t bsp_led_get(void);
void bsp_led_tick(void); /* 主循环调用，500 ms 翻转 */

#endif /* BSP_LED_H */