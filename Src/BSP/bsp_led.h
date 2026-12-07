#ifndef BSP_LED_H
#define BSP_LED_H

#include <stdint.h>

/* WeAct STM32G431 core board: user LED on PC6. */
#define BSP_LED_ACTIVE_LOW 0

void bsp_led_init(void);
void bsp_led_set(uint8_t on);
void bsp_led_toggle(void);
uint8_t bsp_led_get(void);
void bsp_led_tick(void);

#endif /* BSP_LED_H */