/**
 * @file    heartbeat.c
 * @brief   Heartbeat LED on PC6 using TIM3_CH1 hardware PWM.
 *          Ultra-smooth gamma-corrected sine wave breathing.
 *
 * Key improvements for silk-smooth breathing:
 *   1. 256 steps (2.56x more granularity than original 100)
 *   2. 8ms update interval (2.5x faster than original 20ms)
 *   3. Gamma correction (gamma=2.6) compensates for non-linear
 *      human eye brightness perception — expands the low-brightness
 *      range where stepping is most visible
 *   4. Pure sine wave ensures seamless derivatives at peak and trough
 *      (no kinks or discontinuities in the brightness curve)
 *   5. Minimum duty of 30 maintains a faint glow at the dimmest point
 *      (avoids abrupt on/off transitions)
 *
 * Formula:  duty = 30 + ((sin(2*pi*t - pi/2) + 1) / 2)^2.6 * 1670
 *           where t = step / 256, range: 30..1700
 */

#include "heartbeat.h"

static uint8_t  s_enabled = 0;
static uint32_t s_last_tick = 0;
static uint16_t s_phase = 0;

/*
 * Auto-generated gamma-corrected sine wave table
 * 256 steps, gamma=2.6, range 30..1700
 * Period: 256 * 8ms = 2048ms
 * Formula: duty = 30 + ((sin(2*pi*t - pi/2)+1)/2)^2.6 * 1670
 */
static const uint16_t s_tbl[HEARTBEAT_STEPS] = {
      30,   30,   30,   30,   30,   30,   30,   30,   30,   30,   30,   30,
      30,   30,   30,   30,   30,   30,   31,   31,   31,   31,   32,   32,
      33,   33,   34,   35,   36,   37,   38,   40,   41,   43,   45,   48,
      50,   53,   56,   60,   63,   68,   72,   77,   83,   88,   95,  101,
     109,  116,  125,  134,  143,  153,  164,  175,  187,  199,  212,  226,
     241,  256,  272,  288,  305,  323,  342,  361,  381,  402,  423,  445,
     468,  491,  515,  539,  564,  590,  616,  643,  670,  697,  725,  753,
     782,  811,  840,  869,  899,  929,  958,  988, 1018, 1048, 1078, 1107,
    1136, 1166, 1194, 1223, 1251, 1279, 1306, 1332, 1358, 1384, 1408, 1432,
    1456, 1478, 1499, 1520, 1540, 1558, 1576, 1593, 1608, 1622, 1636, 1648,
    1659, 1668, 1677, 1684, 1690, 1694, 1697, 1699, 1700, 1699, 1697, 1694,
    1690, 1684, 1677, 1668, 1659, 1648, 1636, 1622, 1608, 1593, 1576, 1558,
    1540, 1520, 1499, 1478, 1456, 1432, 1408, 1384, 1358, 1332, 1306, 1279,
    1251, 1223, 1194, 1166, 1136, 1107, 1078, 1048, 1018,  988,  958,  929,
     899,  869,  840,  811,  782,  753,  725,  697,  670,  643,  616,  590,
     564,  539,  515,  491,  468,  445,  423,  402,  381,  361,  342,  323,
     305,  288,  272,  256,  241,  226,  212,  199,  187,  175,  164,  153,
     143,  134,  125,  116,  109,  101,   95,   88,   83,   77,   72,   68,
      63,   60,   56,   53,   50,   48,   45,   43,   41,   40,   38,   37,
      36,   35,   34,   33,   33,   32,   32,   31,   31,   31,   31,   30,
      30,   30,   30,   30,   30,   30,   30,   30,   30,   30,   30,   30,
      30,   30,   30,   30
};

void heartbeat_init(void)
{
    __HAL_RCC_TIM3_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();

    GPIO_InitTypeDef g = {0};
    g.Pin = HEARTBEAT_LED_PIN;
    g.Mode = GPIO_MODE_AF_PP;
    g.Pull = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    g.Alternate = HEARTBEAT_TIM_AF;
    HAL_GPIO_Init(HEARTBEAT_LED_PORT, &g);

    TIM3->PSC   = 0;
    TIM3->ARR   = HEARTBEAT_ARR;
    TIM3->CCR1  = 30;   /* Start at dimmest point */
    TIM3->CCMR1 = TIM_CCMR1_OC1M_1 | TIM_CCMR1_OC1M_2;  /* PWM mode 1 */
    TIM3->CCER  = TIM_CCER_CC1E;
    TIM3->CR1   = TIM_CR1_CEN;

    s_enabled = 1;
    s_last_tick = HAL_GetTick();
    s_phase = 0;
}

void heartbeat_enable(void)  { s_enabled = 1; s_last_tick = HAL_GetTick(); }
void heartbeat_disable(void) { s_enabled = 0; TIM3->CCR1 = 0; }
uint8_t heartbeat_is_enabled(void) { return s_enabled; }

void heartbeat_tick(void)
{
    if (!s_enabled) return;

    uint32_t now = HAL_GetTick();
    /* 8ms interval — 2.5x finer than original 20ms for smoother transitions */
    if (now - s_last_tick < HEARTBEAT_STEP_MS) return;
    s_last_tick = now;

    TIM3->CCR1 = s_tbl[s_phase];
    if (++s_phase >= HEARTBEAT_STEPS) s_phase = 0;
}
