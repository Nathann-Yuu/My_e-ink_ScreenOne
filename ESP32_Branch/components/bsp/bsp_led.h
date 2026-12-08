/**
 * @file  bsp_led.h
 * @brief 板载指示灯（NodeMCU-32S：GPIO2）。
 */
#ifndef BSP_LED_H
#define BSP_LED_H

#include <stdint.h>

/* 有效电平：NodeMCU-32S 板载 LED 为高电平点亮。 */
#define BSP_LED_ACTIVE_LEVEL 1

void bsp_led_init(void);
void bsp_led_set(uint8_t on);

#endif /* BSP_LED_H */