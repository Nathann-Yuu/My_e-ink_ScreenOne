/**
  ******************************************************************************
  * @file    ws2812.c
  * @brief   WS2812B LED matrix driver using DWT cycle counter (PA7)
  *          Enhanced: Gamma correction, brightness control, color blending
  ******************************************************************************
  */

#include "ws2812.h"

/* GPIO bit-band set/reset macros */
#define GPIO_BIT_SET(port, mask)    ((port)->BSRR = (mask))
#define GPIO_BIT_RESET(port, mask)  ((port)->BSRR = (uint32_t)(mask) << 16U)

/* WS2812B timing (800KHz, ±300ns tolerance) */
/* T0H: 0.35us ~ 350ns  (59 cycles @ 170MHz)
   T0L: 0.80us ~ 800ns  (136 cycles)
   T1H: 0.70us ~ 700ns  (119 cycles)
   T1L: 0.60us ~ 600ns  (102 cycles)
   RES: > 50us         (>8500 cycles) */

/* GPIO pin mask for BSRR */
#define WS2812_PIN_MASK  (1U << 7)

/* Display buffer: GRB format, with brightness pre-applied */
static ws2812_color_t led_buffer[WS2812_NUM_LEDS];

/* Global brightness (0-255, applied via gamma in ws2812_show) */
static uint8_t global_brightness = 255;

/* === Gamma correction table (gamma = 2.6) === */
/* Compensates for non-linear perception of brightness by human eye */
static const uint8_t gamma_table[256] = {
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   1,
    1,   1,   1,   1,   1,   1,   1,   1,   1,   2,   2,   2,   2,   2,   2,   2,
    3,   3,   3,   3,   3,   4,   4,   4,   4,   5,   5,   5,   5,   6,   6,   6,
    7,   7,   7,   8,   8,   8,   9,   9,   9,  10,  10,  11,  11,  11,  12,  12,
   13,  13,  14,  14,  15,  15,  16,  16,  17,  17,  18,  18,  19,  20,  20,  21,
   21,  22,  23,  23,  24,  25,  25,  26,  27,  28,  28,  29,  30,  31,  31,  32,
   33,  34,  35,  35,  36,  37,  38,  39,  40,  41,  42,  43,  44,  45,  46,  47,
   48,  49,  50,  51,  52,  53,  54,  55,  57,  58,  59,  60,  61,  63,  64,  65,
   66,  68,  69,  70,  72,  73,  74,  76,  77,  78,  80,  81,  83,  84,  86,  87,
   89,  90,  92,  93,  95,  96,  98, 100, 101, 103, 105, 106, 108, 110, 111, 113,
  115, 116, 118, 120, 122, 123, 125, 127, 129, 131, 132, 134, 136, 138, 140, 142,
  144, 146, 148, 150, 152, 154, 156, 158, 160, 162, 164, 167, 169, 171, 173, 175,
  177, 180, 182, 184, 186, 189, 191, 193, 195, 198, 200, 202, 205, 207, 209, 212,
  214, 216, 219, 221, 224, 226, 229, 231, 234, 236, 239, 241, 244, 246, 249, 251,
  254, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
  255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255
};

/* === Initialization === */

void ws2812_init(void)
{
    /* Enable DWT cycle counter */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    /* Enable GPIOA clock */
    WS2812_GPIO_CLK_ENABLE();

    /* Configure PA7 as push-pull output, high speed */
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = WS2812_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(WS2812_PORT, &gpio);

    /* Set PA7 low initially */
    GPIO_BIT_RESET(WS2812_PORT, WS2812_PIN_MASK);

    /* Clear LED buffer */
    for (uint16_t i = 0; i < WS2812_NUM_LEDS; i++) {
        led_buffer[i] = WS2812_BLACK;
    }

    /* Reset LED strip */
    ws2812_show();
}

/* === Buffer manipulation === */

void ws2812_set_led(uint16_t idx, ws2812_color_t color)
{
    if (idx < WS2812_NUM_LEDS) {
        led_buffer[idx] = color;
    }
}

void ws2812_set_all(ws2812_color_t color)
{
    for (uint16_t i = 0; i < WS2812_NUM_LEDS; i++) {
        led_buffer[i] = color;
    }
}

void ws2812_clear(void)
{
    ws2812_set_all(WS2812_BLACK);
}

ws2812_color_t ws2812_get_led(uint16_t idx)
{
    if (idx < WS2812_NUM_LEDS) {
        return led_buffer[idx];
    }
    return WS2812_BLACK;
}

/* Set pixel at matrix coordinate (x: 0-7, y: 0-3) */
void ws2812_set_pixel(uint8_t x, uint8_t y, ws2812_color_t color)
{
    if (x >= WS2812_MATRIX_WIDTH || y >= WS2812_MATRIX_HEIGHT) return;

    /* Snake layout: even rows left-to-right, odd rows right-to-left */
    uint16_t idx;
    if (y % 2 == 0) {
        idx = y * WS2812_MATRIX_WIDTH + x;
    } else {
        idx = y * WS2812_MATRIX_WIDTH + (WS2812_MATRIX_WIDTH - 1 - x);
    }
    ws2812_set_led(idx, color);
}

/* === Gamma correction and color utilities === */

uint8_t ws2812_gamma(uint8_t v)
{
    return gamma_table[v];
}

ws2812_color_t ws2812_gamma_color(ws2812_color_t c)
{
    ws2812_color_t result;
    result.r = gamma_table[c.r];
    result.g = gamma_table[c.g];
    result.b = gamma_table[c.b];
    return result;
}

ws2812_color_t ws2812_blend(ws2812_color_t a, ws2812_color_t b, uint8_t amount)
{
    /* amount: 0 = color a, 255 = color b */
    uint16_t inv = 255 - amount;
    ws2812_color_t result;
    result.r = (uint8_t)(((uint16_t)a.r * inv + (uint16_t)b.r * amount) / 255);
    result.g = (uint8_t)(((uint16_t)a.g * inv + (uint16_t)b.g * amount) / 255);
    result.b = (uint8_t)(((uint16_t)a.b * inv + (uint16_t)b.b * amount) / 255);
    return result;
}

ws2812_color_t ws2812_scale(ws2812_color_t c, uint8_t scale)
{
    ws2812_color_t result;
    result.r = (uint8_t)(((uint16_t)c.r * scale) / 255);
    result.g = (uint8_t)(((uint16_t)c.g * scale) / 255);
    result.b = (uint8_t)(((uint16_t)c.b * scale) / 255);
    return result;
}

void ws2812_set_brightness(uint8_t brightness)
{
    global_brightness = brightness;
}

uint8_t ws2812_get_brightness(void)
{
    return global_brightness;
}

/* === HSV to RGB conversion === */

/* Standard HSV to RGB (hue: 0-359, sat: 0-255, val: 0-255) */
ws2812_color_t ws2812_hsv_to_rgb(uint16_t hue, uint8_t sat, uint8_t val)
{
    ws2812_color_t rgb;

    if (sat == 0) {
        rgb.r = rgb.g = rgb.b = val;
        return rgb;
    }

    uint8_t region = (uint8_t)(hue / 60);
    uint16_t remainder = (hue - region * 60) * 6;

    uint8_t p = (uint8_t)(((uint16_t)val * (255 - sat)) / 255);
    uint8_t q = (uint8_t)(((uint16_t)val * (255 - ((uint16_t)sat * remainder) / 255)) / 255);
    uint8_t t = (uint8_t)(((uint16_t)val * (255 - ((uint16_t)sat * (255 - remainder)) / 255)) / 255);

    switch (region) {
        case 0:  rgb = (ws2812_color_t){val, t, p}; break;
        case 1:  rgb = (ws2812_color_t){q, val, p}; break;
        case 2:  rgb = (ws2812_color_t){p, val, t}; break;
        case 3:  rgb = (ws2812_color_t){p, q, val}; break;
        case 4:  rgb = (ws2812_color_t){t, p, val}; break;
        default: rgb = (ws2812_color_t){val, p, q}; break;
    }

    return rgb;
}

/* HSV to RGB with 16-bit hue precision (hue: 0-1535 for 6x finer gradient) */
ws2812_color_t ws2812_hsv_to_rgb_smooth(uint16_t hue, uint8_t sat, uint8_t val)
{
    ws2812_color_t rgb;

    if (sat == 0) {
        rgb.r = rgb.g = rgb.b = val;
        return rgb;
    }

    hue = hue % 1536;
    uint8_t region = (uint8_t)(hue / 256);
    uint16_t remainder = hue - region * 256;

    uint8_t p = (uint8_t)(((uint32_t)val * (255 - sat)) / 255);
    uint8_t q = (uint8_t)(((uint32_t)val * (255 - ((uint32_t)sat * remainder) / 256)) / 255);
    uint8_t t = (uint8_t)(((uint32_t)val * (255 - ((uint32_t)sat * (256 - remainder)) / 256)) / 255);

    switch (region) {
        case 0:  rgb = (ws2812_color_t){val, t, p}; break;
        case 1:  rgb = (ws2812_color_t){q, val, p}; break;
        case 2:  rgb = (ws2812_color_t){p, val, t}; break;
        case 3:  rgb = (ws2812_color_t){p, q, val}; break;
        case 4:  rgb = (ws2812_color_t){t, p, val}; break;
        default: rgb = (ws2812_color_t){val, p, q}; break;
    }

    return rgb;
}

/* === Send data to LEDs === */

/* Assembly-optimized bit sender for minimal jitter */
static inline void ws2812_send_bit_0(void)
{
    uint32_t start = DWT->CYCCNT;
    GPIO_BIT_SET(WS2812_PORT, WS2812_PIN_MASK);    /* High */
    while ((DWT->CYCCNT - start) < 59) ;            /* ~350ns */
    GPIO_BIT_RESET(WS2812_PORT, WS2812_PIN_MASK);  /* Low */
    while ((DWT->CYCCNT - start) < 195) ;           /* ~1150ns total */
}

static inline void ws2812_send_bit_1(void)
{
    uint32_t start = DWT->CYCCNT;
    GPIO_BIT_SET(WS2812_PORT, WS2812_PIN_MASK);    /* High */
    while ((DWT->CYCCNT - start) < 119) ;           /* ~700ns */
    GPIO_BIT_RESET(WS2812_PORT, WS2812_PIN_MASK);  /* Low */
    while ((DWT->CYCCNT - start) < 221) ;           /* ~1300ns total */
}

static void ws2812_send_byte(uint8_t byte)
{
    /* Send MSB first */
    for (int8_t i = 7; i >= 0; i--) {
        if (byte & (1 << i)) {
            ws2812_send_bit_1();
        } else {
            ws2812_send_bit_0();
        }
    }
}

void ws2812_show(void)
{
    /* Pre-compute brightness scaling factor with gamma */
    uint8_t b = global_brightness;

    /* Disable interrupts during transmission (~2.4ms for 32 LEDs) */
    __disable_irq();

    for (uint16_t i = 0; i < WS2812_NUM_LEDS; i++) {
        /* Apply brightness scaling and gamma correction */
        uint8_t r, g, bl;

        if (b == 255) {
            r  = gamma_table[led_buffer[i].r];
            g  = gamma_table[led_buffer[i].g];
            bl = gamma_table[led_buffer[i].b];
        } else {
            /* Scale by brightness then apply gamma */
            uint16_t sr = ((uint16_t)led_buffer[i].r * b) / 255;
            uint16_t sg = ((uint16_t)led_buffer[i].g * b) / 255;
            uint16_t sb = ((uint16_t)led_buffer[i].b * b) / 255;
            r  = gamma_table[sr];
            g  = gamma_table[sg];
            bl = gamma_table[sb];
        }

        /* WS2812B expects GRB order */
        ws2812_send_byte(g);
        ws2812_send_byte(r);
        ws2812_send_byte(bl);
    }

    /* Re-enable interrupts */
    __enable_irq();

    /* Reset latch: >50us low */
    for (volatile uint32_t i = 0; i < 2000; i++) ;
}