/**
 * @file  bsp_led.c
 * @brief PC6 心跳灯：初始化、直接控制与 500 ms 自动翻转。
 *
 * 心跳灯与面板无关，即使屏没接对也能指示 MCU 在运行。
 * 电平极性由 BSP_LED_ACTIVE_LOW 决定，默认高电平点亮。
 */
#include "bsp_led.h"

#include "stm32g4xx.h"
#include "stm32g4xx_ll_bus.h"
#include "stm32g4xx_ll_gpio.h"

#include "bsp_system.h"

#define BSP_LED_PORT GPIOC
#define BSP_LED_PIN LL_GPIO_PIN_6

static uint8_t s_on;
static uint32_t s_last_tick;

/**
 * @brief 按有效电平把逻辑状态写到引脚。
 *
 * @param on 1 = 点亮，0 = 熄灭（与引脚电平的对应关系见 BSP_LED_ACTIVE_LOW）
 */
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

/**
 * @brief 配置 PC6 为推挽输出并熄灭。
 */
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

/**
 * @brief 直接设置灯的状态，并记录到 s_on 供 tick 使用。
 */
void bsp_led_set(uint8_t on)
{
    s_on = (on != 0U) ? 1U : 0U;
    bsp_led_write(s_on);
}

/**
 * @brief 翻转当前状态。
 */
void bsp_led_toggle(void)
{
    bsp_led_set((uint8_t)!s_on);
}

/**
 * @brief 读取当前逻辑状态（1 = 点亮）。
 */
uint8_t bsp_led_get(void)
{
    return s_on;
}

/**
 * @brief 主循环心跳：每 500 ms 翻转一次。
 *
 * 不阻塞、不依赖中断，主循环被长刷新阻塞时心跳会暂停，
 * 恢复后继续按 500 ms 节拍运行。
 */
void bsp_led_tick(void)
{
    uint32_t now = bsp_millis();

    if ((now - s_last_tick) >= 500U) {
        s_last_tick = now;
        bsp_led_toggle();
    }
}