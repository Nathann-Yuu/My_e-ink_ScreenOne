#include "bsp_led.h"

#include "stm32g4xx.h"
#include "stm32g4xx_ll_bus.h"
#include "stm32g4xx_ll_gpio.h"

#include "bsp_system.h"

#define BSP_LED_PORT GPIOC
#define BSP_LED_PIN LL_GPIO_PIN_6

static uint8_t s_on;
static uint32_t s_last_tick;

static void bsp_led_write(uint8_t on)
{
#if BSP_LED_ACTIVE_LOW
    if (on) {
        LL_GPIO_ResetOutputPin(BSP_LED_PORT, BSP_LED_PIN);
    } else {
        LL_GPIO_SetOutputPin(BSP_LED_PORT, BSP_LED_PIN);
    }
#else
    if (on) {
        LL_GPIO_SetOutputPin(BSP_LED_PORT, BSP_LED_PIN);
    } else {
        LL_GPIO_ResetOutputPin(BSP_LED_PORT, BSP_LED_PIN);
    }
#endif
}

void bsp_led_init(void)
{
    LL_AHB2_GRP1_EnableClock(LL_AHB2_GRP1_PERIPH_GPIOC);
    LL_GPIO_ResetOutputPin(BSP_LED_PORT, BSP_LED_PIN);
    LL_GPIO_SetPinMode(BSP_LED_PORT, BSP_LED_PIN, LL_GPIO_MODE_OUTPUT);
    LL_GPIO_SetPinOutputType(BSP_LED_PORT, BSP_LED_PIN, LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_SetPinSpeed(BSP_LED_PORT, BSP_LED_PIN, LL_GPIO_SPEED_FREQ_LOW);
    LL_GPIO_SetPinPull(BSP_LED_PORT, BSP_LED_PIN, LL_GPIO_PULL_NO);
    bsp_led_set(0U);
}

void bsp_led_set(uint8_t on)
{
    s_on = (on != 0U) ? 1U : 0U;
    bsp_led_write(s_on);
}

void bsp_led_toggle(void)
{
    bsp_led_set((uint8_t)!s_on);
}

uint8_t bsp_led_get(void)
{
    return s_on;
}

void bsp_led_tick(void)
{
    uint32_t now = bsp_millis();

    if ((now - s_last_tick) >= 500U) {
        s_last_tick = now;
        bsp_led_toggle();
    }
}