/**
  ******************************************************************************
  * @file    led_mode.c
  * @brief   LED animation modes for WS2812B matrix
  *          Enhanced: 15 modes with gamma correction and smooth gradients
  ******************************************************************************
  */

#include "led_mode.h"
#include <string.h>

/* === State === */
static led_mode_t current_mode = LED_MODE_OFF;
static ws2812_color_t base_color = WS2812_CYAN;
static uint8_t anim_speed = 128;
static uint8_t brightness = 255;

/* Animation timing */
static uint32_t last_tick_ms = 0;
static uint16_t frame_counter = 0;
static uint16_t phase = 0;  /* Generic phase counter for animations */

/* === Simple pseudo-random number generator === */
static uint32_t rng_state = 12345;
static uint16_t rand16(void)
{
    rng_state = (rng_state * 1103515245U + 12345U) & 0x7FFFFFFFU;
    return (uint16_t)(rng_state >> 16);
}

/* === Breathing sine wave lookup table (256 steps) === */
/* Pure sine wave with breath_gamma=0.8, range 80..255
 * Min=80 → global_gamma[80]=21 ≈ 8% brightness (visible glow, never off)
 * Effective gamma = 0.8 * 2.6 = 2.08 (smooth perceptual curve)
 * Period: 256 steps × frame_interval (3-8s depending on speed)
 */
static const uint8_t breathing_table[256] = {
     80,  80,  80,  81,  81,  82,  83,  83,  84,  85,  86,  87,
     88,  89,  90,  92,  93,  94,  95,  97,  98, 100, 101, 103,
    104, 106, 107, 109, 111, 112, 114, 116, 118, 119, 121, 123,
    125, 127, 129, 131, 133, 134, 136, 138, 140, 142, 144, 146,
    148, 150, 152, 154, 156, 158, 160, 162, 164, 167, 169, 171,
    173, 175, 177, 179, 181, 182, 184, 186, 188, 190, 192, 194,
    196, 198, 200, 201, 203, 205, 207, 209, 210, 212, 214, 215,
    217, 218, 220, 222, 223, 225, 226, 228, 229, 230, 232, 233,
    234, 235, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246,
    247, 247, 248, 249, 250, 250, 251, 251, 252, 252, 253, 253,
    254, 254, 254, 254, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 254, 254, 254, 254, 253, 253, 252, 252, 251, 251, 250,
    250, 249, 248, 247, 247, 246, 245, 244, 243, 242, 241, 240,
    239, 238, 237, 235, 234, 233, 232, 230, 229, 228, 226, 225,
    223, 222, 220, 218, 217, 215, 214, 212, 210, 209, 207, 205,
    203, 201, 200, 198, 196, 194, 192, 190, 188, 186, 184, 182,
    181, 179, 177, 175, 173, 171, 169, 167, 164, 162, 160, 158,
    156, 154, 152, 150, 148, 146, 144, 142, 140, 138, 136, 134,
    133, 131, 129, 127, 125, 123, 121, 119, 118, 116, 114, 112,
    111, 109, 107, 106, 104, 103, 101, 100,  98,  97,  95,  94,
     93,  92,  90,  89,  88,  87,  86,  85,  84,  83,  83,  82,
     81,  81,  80,  80
};

/* === Mode names === */
static const char *mode_names[] = {
    "OFF", "STATIC", "RAINBOW", "BREATHING", "CHASE",
    "SPARKLE", "SNAKE", "WAVE", "FIRE", "AURORA",
    "MATRIX", "RIPPLE", "CONFETTI", "GRADIENT", "COLOR_CYCLE"
};

/* === API functions === */

void led_mode_init(void)
{
    current_mode = LED_MODE_OFF;
    base_color = WS2812_CYAN;
    anim_speed = 128;
    brightness = 255;
    phase = 0;
    frame_counter = 0;
    ws2812_set_brightness(brightness);
    ws2812_clear();
    ws2812_show();
}

void led_mode_set(led_mode_t mode)
{
    if (mode < LED_MODE_COUNT) {
        current_mode = mode;
        phase = 0;
        frame_counter = 0;
        if (mode == LED_MODE_OFF) {
            ws2812_clear();
            ws2812_show();
        }
    }
}

led_mode_t led_mode_get(void) { return current_mode; }

const char *led_mode_name(led_mode_t mode)
{
    if (mode < LED_MODE_COUNT) return mode_names[mode];
    return "UNKNOWN";
}

void led_mode_set_color(ws2812_color_t color) { base_color = color; }
ws2812_color_t led_mode_get_color(void) { return base_color; }

void led_mode_set_speed(uint8_t speed) { anim_speed = speed; }
uint8_t led_mode_get_speed(void) { return anim_speed; }

void led_mode_set_brightness(uint8_t b)
{
    brightness = b;
    ws2812_set_brightness(b);
}
uint8_t led_mode_get_brightness(void) { return brightness; }

/* === Animation update interval calculation === */
/* Default: speed=0 → 200ms/frame, speed=255 → 20ms/frame */
/* Breathing mode: independent fast interval for smooth sine (3-8s cycle) */
static uint32_t get_frame_interval(void)
{
    if (current_mode == LED_MODE_BREATHING) {
        /* Breathing: period 3s(speed=255) ~ 8s(speed=0), 256 steps per cycle */
        uint32_t period_ms = 8000 - ((uint32_t)anim_speed * 5000) / 255;
        return period_ms / 256;
    }
    return 200 - ((uint32_t)anim_speed * 180) / 255;
}

/* === Individual mode implementations === */

/* OFF: All LEDs off */
static void mode_off(void)
{
    ws2812_clear();
}

/* STATIC: Solid color */
static void mode_static(void)
{
    ws2812_set_all(base_color);
}

/* RAINBOW: Smooth hue rotation across matrix */
static void mode_rainbow(void)
{
    /* Use 16-bit hue for smoother gradient (0-1535) */
    uint16_t base_hue = (phase * 4) % 1536;
    for (uint8_t y = 0; y < WS2812_MATRIX_HEIGHT; y++) {
        for (uint8_t x = 0; x < WS2812_MATRIX_WIDTH; x++) {
            /* Hue varies by position for wave effect */
            uint16_t hue = (base_hue + (uint16_t)(x * 48 + y * 32)) % 1536;
            ws2812_color_t c = ws2812_hsv_to_rgb_smooth(hue, 255, 255);
            ws2812_set_pixel(x, y, c);
        }
    }
    phase += 2;
}

/* BREATHING: Smooth sine wave breathing with gamma-corrected lookup table */
static void mode_breathing(void)
{
    /* Direct table lookup - 256 steps of pure sine wave
     * Min brightness=80 (never fully off, ~8% after global gamma)
     * No integer division, no approximation - perfectly smooth */
    uint8_t val = breathing_table[(uint8_t)phase];
    ws2812_color_t c = ws2812_scale(base_color, val);
    ws2812_set_all(c);
    phase += 1;
}

/* CHASE: Running light with fading trail */
static void mode_chase(void)
{
    ws2812_clear();
    uint8_t pos = (phase / 4) % WS2812_NUM_LEDS;

    /* Main light */
    ws2812_set_led(pos, base_color);

    /* Trailing fade */
    for (uint8_t i = 1; i <= 4; i++) {
        uint8_t trail_pos = (pos + WS2812_NUM_LEDS - i) % WS2812_NUM_LEDS;
        uint8_t scale = (uint8_t)(255 - i * 60);
        ws2812_set_led(trail_pos, ws2812_scale(base_color, scale));
    }

    /* Leading fade */
    for (uint8_t i = 1; i <= 2; i++) {
        uint8_t lead_pos = (pos + i) % WS2812_NUM_LEDS;
        uint8_t scale = (uint8_t)(255 - i * 100);
        ws2812_set_led(lead_pos, ws2812_scale(base_color, scale));
    }

    phase += 1;
}

/* SPARKLE: Random twinkling */
static void mode_sparkle(void)
{
    /* Fade all LEDs slightly */
    for (uint16_t i = 0; i < WS2812_NUM_LEDS; i++) {
        ws2812_color_t c = ws2812_get_led(i);
        c = ws2812_scale(c, 200);
        ws2812_set_led(i, c);
    }

    /* Random sparkles */
    uint8_t num_sparks = 3 + (rand16() % 4);
    for (uint8_t i = 0; i < num_sparks; i++) {
        uint16_t idx = rand16() % WS2812_NUM_LEDS;
        uint8_t hue = rand16() % 360;
        ws2812_color_t c = ws2812_hsv_to_rgb(hue, 200, 255);
        ws2812_set_led(idx, c);
    }
}

/* SNAKE: Snake animation with smooth movement */
static void mode_snake(void)
{
    static uint8_t snake_pos = 0;
    static int8_t snake_dir = 1;

    ws2812_clear();

    /* Snake body with fading tail */
    for (uint8_t i = 0; i < 6; i++) {
        int16_t pos = (int16_t)snake_pos - i * snake_dir;
        if (pos >= 0 && pos < WS2812_NUM_LEDS) {
            uint8_t scale = (uint8_t)(255 - i * 40);
            ws2812_color_t c = ws2812_scale(base_color, scale);
            ws2812_set_led((uint8_t)pos, c);
        }
    }

    snake_pos += snake_dir;
    if (snake_pos >= WS2812_NUM_LEDS - 1 || snake_pos == 0) {
        snake_dir = -snake_dir;
    }
}

/* WAVE: Sine wave across the matrix */
static void mode_wave(void)
{
    for (uint8_t x = 0; x < WS2812_MATRIX_WIDTH; x++) {
        uint16_t wave_val = ((x * 32 + phase * 3) % 360);
        /* Convert to brightness using sine approximation */
        uint8_t brightness_val;
        uint16_t angle = wave_val % 180;
        if (angle < 90) {
            brightness_val = (uint8_t)((angle * 255) / 90);
        } else {
            brightness_val = (uint8_t)(((180 - angle) * 255) / 90);
        }

        ws2812_color_t c = ws2812_scale(base_color, brightness_val);
        for (uint8_t y = 0; y < WS2812_MATRIX_HEIGHT; y++) {
            ws2812_set_pixel(x, y, c);
        }
    }
    phase += 5;
}

/* FIRE: Flame effect with random flickering */
static void mode_fire(void)
{
    for (uint8_t x = 0; x < WS2812_MATRIX_WIDTH; x++) {
        for (uint8_t y = 0; y < WS2812_MATRIX_HEIGHT; y++) {
            /* Bottom is hotter, top is cooler */
            uint8_t heat = 200 - y * 40;
            /* Add random flicker */
            heat = (uint8_t)(heat + (rand16() % 60) - 30);
            if (heat > 255) heat = 255;

            /* Fire color: red-orange-yellow gradient based on heat */
            uint8_t hue = (uint8_t)(heat / 4);  /* 0-63 range → red to yellow */
            ws2812_color_t c = ws2812_hsv_to_rgb(hue, 255, heat);
            ws2812_set_pixel(x, y, c);
        }
    }
}

/* AURORA: Flowing aurora borealis */
static void mode_aurora(void)
{
    for (uint8_t x = 0; x < WS2812_MATRIX_WIDTH; x++) {
        for (uint8_t y = 0; y < WS2812_MATRIX_HEIGHT; y++) {
            /* Multiple sine waves for organic feel */
            uint16_t hue1 = (phase * 3 + x * 48) % 1536;
            uint16_t hue2 = (phase * 2 + y * 96 + x * 24) % 1536;

            /* Blend two hues */
            ws2812_color_t c1 = ws2812_hsv_to_rgb_smooth(hue1, 200, 180);
            ws2812_color_t c2 = ws2812_hsv_to_rgb_smooth(hue2, 180, 120);

            uint8_t blend_amt = (uint8_t)((x * 32 + phase) % 256);
            ws2812_color_t c = ws2812_blend(c1, c2, blend_amt);
            ws2812_set_pixel(x, y, c);
        }
    }
    phase += 2;
}

/* MATRIX: Matrix rain effect */
static void mode_matrix(void)
{
    static int8_t drops[WS2812_MATRIX_WIDTH];
    static uint8_t init_done = 0;

    if (!init_done) {
        for (uint8_t i = 0; i < WS2812_MATRIX_WIDTH; i++) {
            drops[i] = -1;
        }
        init_done = 1;
    }

    /* Fade all LEDs */
    for (uint16_t i = 0; i < WS2812_NUM_LEDS; i++) {
        ws2812_color_t c = ws2812_get_led(i);
        c = ws2812_scale(c, 160);
        ws2812_set_led(i, c);
    }

    /* Update and draw drops */
    for (uint8_t x = 0; x < WS2812_MATRIX_WIDTH; x++) {
        if (drops[x] < 0) {
            /* Randomly start new drop */
            if ((rand16() % 20) == 0) {
                drops[x] = 0;
            }
        } else {
            /* Draw bright head */
            if (drops[x] < WS2812_MATRIX_HEIGHT) {
                ws2812_set_pixel(x, drops[x], WS2812_GREEN);
            }
            drops[x]++;
            if (drops[x] > WS2812_MATRIX_HEIGHT + 2) {
                drops[x] = -1;
            }
        }
    }
}

/* RIPPLE: Water ripple effect */
static void mode_ripple(void)
{
    static uint8_t ripple_center_x = 4;
    static uint8_t ripple_center_y = 2;
    static uint8_t ripple_phase = 0;

    ws2812_clear();

    for (uint8_t x = 0; x < WS2812_MATRIX_WIDTH; x++) {
        for (uint8_t y = 0; y < WS2812_MATRIX_HEIGHT; y++) {
            /* Distance from center */
            int16_t dx = (int16_t)x - ripple_center_x;
            int16_t dy = (int16_t)y - ripple_center_y;
            uint8_t dist = (uint8_t)(dx * dx + dy * dy);

            /* Ripple: brightness based on distance and phase */
            int16_t wave = (int16_t)dist - ripple_phase;
            if (wave < 0) wave = -wave;
            wave = wave % 16;

            uint8_t brightness_val;
            if (wave < 8) {
                brightness_val = (uint8_t)(255 - wave * 20);
            } else {
                brightness_val = (uint8_t)(255 - (16 - wave) * 20);
            }

            ws2812_color_t c = ws2812_scale(base_color, brightness_val);
            ws2812_set_pixel(x, y, c);
        }
    }

    ripple_phase += 2;
    if (ripple_phase > 32) {
        ripple_phase = 0;
        /* Move ripple center randomly */
        ripple_center_x = rand16() % WS2812_MATRIX_WIDTH;
        ripple_center_y = rand16() % WS2812_MATRIX_HEIGHT;
    }
}

/* CONFETTI: Colorful confetti particles */
static void mode_confetti(void)
{
    /* Fade all LEDs */
    for (uint16_t i = 0; i < WS2812_NUM_LEDS; i++) {
        ws2812_color_t c = ws2812_get_led(i);
        c = ws2812_scale(c, 220);
        ws2812_set_led(i, c);
    }

    /* Random colorful particles */
    uint8_t num = 2 + (rand16() % 3);
    for (uint8_t i = 0; i < num; i++) {
        uint16_t idx = rand16() % WS2812_NUM_LEDS;
        uint16_t hue = rand16() % 1536;
        ws2812_color_t c = ws2812_hsv_to_rgb_smooth(hue, 255, 255);
        ws2812_set_led(idx, c);
    }
}

/* GRADIENT: Smooth gradient sweep */
static void mode_gradient(void)
{
    uint16_t base_hue = (phase * 3) % 1536;
    for (uint8_t x = 0; x < WS2812_MATRIX_WIDTH; x++) {
        uint16_t hue = (base_hue + (uint16_t)x * 96) % 1536;
        ws2812_color_t c = ws2812_hsv_to_rgb_smooth(hue, 255, 220);
        for (uint8_t y = 0; y < WS2812_MATRIX_HEIGHT; y++) {
            ws2812_set_pixel(x, y, c);
        }
    }
    phase += 2;
}

/* COLOR_CYCLE: Cycle all LEDs through all hues together */
static void mode_color_cycle(void)
{
    uint16_t hue = (phase * 5) % 1536;
    ws2812_color_t c = ws2812_hsv_to_rgb_smooth(hue, 255, 255);
    ws2812_set_all(c);
    phase += 2;
}

/* === Main tick function === */
int led_mode_tick(void)
{
    uint32_t now = HAL_GetTick();
    uint32_t interval = get_frame_interval();

    if (now - last_tick_ms < interval) {
        return 0;
    }
    last_tick_ms = now;
    frame_counter++;

    /* Skip animation if mode is OFF or STATIC */
    if (current_mode == LED_MODE_OFF) {
        mode_off();
        ws2812_show();
        return 1;
    }

    if (current_mode == LED_MODE_STATIC) {
        mode_static();
        ws2812_show();
        return 1;
    }

    /* Run the appropriate mode */
    switch (current_mode) {
        case LED_MODE_RAINBOW:    mode_rainbow();    break;
        case LED_MODE_BREATHING:  mode_breathing();  break;
        case LED_MODE_CHASE:      mode_chase();      break;
        case LED_MODE_SPARKLE:    mode_sparkle();    break;
        case LED_MODE_SNAKE:      mode_snake();      break;
        case LED_MODE_WAVE:       mode_wave();       break;
        case LED_MODE_FIRE:       mode_fire();       break;
        case LED_MODE_AURORA:     mode_aurora();     break;
        case LED_MODE_MATRIX:     mode_matrix();     break;
        case LED_MODE_RIPPLE:     mode_ripple();     break;
        case LED_MODE_CONFETTI:   mode_confetti();   break;
        case LED_MODE_GRADIENT:   mode_gradient();   break;
        case LED_MODE_COLOR_CYCLE: mode_color_cycle(); break;
        default: break;
    }

    ws2812_show();
    return 1;
}