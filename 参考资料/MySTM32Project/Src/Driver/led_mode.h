/**
  ******************************************************************************
  * @file    led_mode.h
  * @brief   LED animation modes for WS2812B matrix (enhanced with more modes)
  ******************************************************************************
  */

#ifndef __LED_MODE_H
#define __LED_MODE_H

#include "ws2812.h"

/* LED animation modes (0-14) */
typedef enum {
    LED_MODE_OFF = 0,       /* All LEDs off */
    LED_MODE_STATIC,        /* Static solid color */
    LED_MODE_RAINBOW,       /* Rainbow wave (smooth hue rotation) */
    LED_MODE_BREATHING,     /* Breathing (fade in/out with gamma) */
    LED_MODE_CHASE,         /* Running light chase */
    LED_MODE_SPARKLE,       /* Random sparkle effect */
    LED_MODE_SNAKE,         /* Snake game animation */
    LED_MODE_WAVE,          /* Wave ripple effect */
    LED_MODE_FIRE,          /* Fire/flame effect */
    LED_MODE_AURORA,        /* Aurora borealis (flowing colors) */
    LED_MODE_MATRIX,        /* Matrix rain effect */
    LED_MODE_RIPPLE,        /* Ripple/water drop effect */
    LED_MODE_CONFETTI,      /* Confetti particles */
    LED_MODE_GRADIENT,      /* Smooth gradient sweep */
    LED_MODE_COLOR_CYCLE,   /* Color cycling through all hues */
    LED_MODE_COUNT
} led_mode_t;

/* Initialize the LED mode engine */
void led_mode_init(void);

/* Set the current animation mode */
void led_mode_set(led_mode_t mode);

/* Get the current mode */
led_mode_t led_mode_get(void);

/* Get mode name as string */
const char *led_mode_name(led_mode_t mode);

/* Set base color for static/breathing/etc. */
void led_mode_set_color(ws2812_color_t color);
ws2812_color_t led_mode_get_color(void);

/* Set animation speed (0 = slowest, 255 = fastest) */
void led_mode_set_speed(uint8_t speed);
uint8_t led_mode_get_speed(void);

/* Set global brightness (0-255) */
void led_mode_set_brightness(uint8_t brightness);
uint8_t led_mode_get_brightness(void);

/* Tick function - call this from main loop periodically.
 * Returns 1 if the display was updated, 0 if not yet time to update. */
int led_mode_tick(void);

#endif /* __LED_MODE_H */