/**
 * @file    heartbeat.h
 * @brief   Heartbeat LED driver on PC6 using TIM3_CH1 hardware PWM
 *          Ultra-smooth breathing effect via gamma-corrected sine table
 *
 * Optimizations:
 *   - 256 steps (vs 100) for finer granularity
 *   - 8ms step interval (vs 20ms) for smoother visual transitions
 *   - Gamma correction (gamma=2.6) for perceptual linearity
 *   - Pure sine wave for seamless peak/trough transitions
 *   - Range 30..1700 (slight glow at dimmest, never fully off)
 */

#ifndef __HEARTBEAT_H
#define __HEARTBEAT_H

#include "main.h"

/* LED pin is TIM3_CH1 on PC6 (AF2) */
#define HEARTBEAT_LED_PIN       GPIO_PIN_6
#define HEARTBEAT_LED_PORT      GPIOC
#define HEARTBEAT_TIM           TIM3
#define HEARTBEAT_TIM_AF        GPIO_AF2_TIM3
#define HEARTBEAT_TIM_CHANNEL   TIM_CHANNEL_1

/* Heartbeat parameters */
#define HEARTBEAT_PERIOD_MS     2048    /* Complete breath cycle: 256 * 8ms */
#define HEARTBEAT_STEP_MS       8       /* Duty update interval (finer = smoother) */
#define HEARTBEAT_STEPS         256     /* Number of steps in breathing table */
#define HEARTBEAT_ARR           1700    /* TIM3 auto-reload (PWM period) */

/* Initialize heartbeat LED (TIM3_CH1 PWM on PC6) */
void heartbeat_init(void);

/* Call periodically from main loop to update duty cycle */
void heartbeat_tick(void);

/* Enable/disable heartbeat */
void heartbeat_enable(void);
void heartbeat_disable(void);
uint8_t heartbeat_is_enabled(void);

#endif /* __HEARTBEAT_H */
