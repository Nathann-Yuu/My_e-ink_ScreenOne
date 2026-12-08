/**
  ******************************************************************************
  * @file    ws2812.h
  * @brief   WS2812B LED matrix driver using DWT cycle counter (PA7)
  *          Supports 2x cascaded 4x4 modules = 32 LEDs total
  *          Enhanced: Gamma correction, brightness control, color blending
  ******************************************************************************
  */

#ifndef __WS2812_H
#define __WS2812_H

#include "main.h"

/* Matrix dimensions */
#define WS2812_NUM_MODULES     2   /* Number of cascaded 4x4 modules */
#define WS2812_LEDS_PER_MODULE 16  /* 4x4 = 16 LEDs per module */
#define WS2812_NUM_LEDS        (WS2812_NUM_MODULES * WS2812_LEDS_PER_MODULE)

/* Matrix geometry */
#define WS2812_MATRIX_WIDTH    8   /* 2 modules wide */
#define WS2812_MATRIX_HEIGHT   4   /* 1 module tall (4 rows) */

/* Pin definition */
#define WS2812_PIN             GPIO_PIN_7
#define WS2812_PORT            GPIOA
#define WS2812_GPIO_CLK_ENABLE() __HAL_RCC_GPIOA_CLK_ENABLE()

/* Color struct */
typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
} ws2812_color_t;

/* Preset color definitions */
#define WS2812_BLACK   (ws2812_color_t){0, 0, 0}
#define WS2812_RED     (ws2812_color_t){255, 0, 0}
#define WS2812_GREEN   (ws2812_color_t){0, 255, 0}
#define WS2812_BLUE    (ws2812_color_t){0, 0, 255}
#define WS2812_WHITE   (ws2812_color_t){255, 255, 255}
#define WS2812_YELLOW  (ws2812_color_t){255, 255, 0}
#define WS2812_CYAN    (ws2812_color_t){0, 255, 255}
#define WS2812_MAGENTA (ws2812_color_t){255, 0, 255}
#define WS2812_ORANGE  (ws2812_color_t){255, 128, 0}
#define WS2812_PURPLE  (ws2812_color_t){128, 0, 255}
#define WS2812_PINK    (ws2812_color_t){255, 105, 180}
#define WS2812_LIME    (ws2812_color_t){50, 205, 50}
#define WS2812_TEAL    (ws2812_color_t){0, 128, 128}
#define WS2812_GOLD    (ws2812_color_t){255, 215, 0}

/* Initialize DWT cycle counter and GPIO */
void ws2812_init(void);

/* Set a single LED (index 0..WS2812_NUM_LEDS-1) */
void ws2812_set_led(uint16_t idx, ws2812_color_t color);

/* Set all LEDs to one color */
void ws2812_set_all(ws2812_color_t color);

/* Clear all LEDs (set to black) */
void ws2812_clear(void);

/* Refresh / latch the data to the LEDs */
void ws2812_show(void);

/* Get pixel at matrix (x, y) where 0 <= x < WIDTH, 0 <= y < HEIGHT */
void ws2812_set_pixel(uint8_t x, uint8_t y, ws2812_color_t color);

/* Helper: HSV to RGB conversion (hue: 0-359, sat: 0-255, val: 0-255) */
ws2812_color_t ws2812_hsv_to_rgb(uint16_t hue, uint8_t sat, uint8_t val);

/* Read back a pixel (for effects that need previous state) */
ws2812_color_t ws2812_get_led(uint16_t idx);

/* === Enhanced API === */

/* Gamma correction: apply perceptual brightness curve to 0-255 value */
uint8_t ws2812_gamma(uint8_t v);

/* Apply gamma correction to a color */
ws2812_color_t ws2812_gamma_color(ws2812_color_t c);

/* Blend two colors (amount: 0 = color a, 255 = color b) */
ws2812_color_t ws2812_blend(ws2812_color_t a, ws2812_color_t b, uint8_t amount);

/* Scale color brightness (0-255, 0 = black, 255 = original) */
ws2812_color_t ws2812_scale(ws2812_color_t c, uint8_t scale);

/* Set global brightness (0-255, applied via gamma in ws2812_show) */
void ws2812_set_brightness(uint8_t brightness);
uint8_t ws2812_get_brightness(void);

/* HSV to RGB with 16-bit hue precision for smoother gradients */
ws2812_color_t ws2812_hsv_to_rgb_smooth(uint16_t hue, uint8_t sat, uint8_t val);

#endif /* __WS2812_H */