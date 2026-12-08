/**
 * @file  bsp_led.c
 * @brief 板载指示灯（NodeMCU-32S：GPIO2，高电平点亮）。
 */
#include "bsp_led.h"

#include "driver/gpio.h"

#define BSP_LED_GPIO 2

void bsp_led_init(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << BSP_LED_GPIO,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&cfg);
    bsp_led_set(0);
}

void bsp_led_set(uint8_t on)
{
    gpio_set_level(BSP_LED_GPIO,
                   on ? BSP_LED_ACTIVE_LEVEL : !BSP_LED_ACTIVE_LEVEL);
}