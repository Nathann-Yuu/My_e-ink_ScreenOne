/**
 * @file    usb_cmd.c
 * @brief   USB/CDC command parser - dispatches commands to led_mode
 *
 * Protocol:
 *   Plain ASCII text commands, terminated by \r or \n.
 *   Response: "OK: <msg>\r\n" or "ERR: <msg>\r\n"
 *
 * Commands:
 *   mode <0-14>         Set display mode
 *   color <R> <G> <B>   Set base color (0-255 each)
 *   speed <0-255>       Set animation speed (0=slowest, 255=fastest)
 *   brightness <0-255>  Set global brightness (0=off, 255=full)
 *   status              Show current status
 *   modes               List all available modes
 *   help                This help
 */

#include "usb_cmd.h"
#include "usbd_conf.h"
#include "usbd_cdc_if.h"
#include "led_mode.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* ---- Response helper ---- */
static void respond(const char *msg)
{
    char buf[160];
    int len = snprintf(buf, sizeof(buf), "%s\r\n", msg);
    if (len > 0) {
        CDC_Transmit_FS((uint8_t *)buf, (uint16_t)(len < (int)sizeof(buf) ? len : (int)sizeof(buf) - 1));
    }
}

/* ---- Tokenizer helper ---- */
/* Extracts a token from buf starting at position *pos. Returns 0 if no token found. */
static int get_token(const char *buf, uint32_t len, uint32_t *pos, char *out, uint32_t out_max)
{
    /* Skip whitespace */
    while (*pos < len && (buf[*pos] == ' ' || buf[*pos] == '\t')) (*pos)++;
    if (*pos >= len) return 0;

    uint32_t start = *pos;
    while (*pos < len && buf[*pos] != ' ' && buf[*pos] != '\t') (*pos)++;

    uint32_t tok_len = *pos - start;
    if (tok_len >= out_max) tok_len = out_max - 1;
    memcpy(out, &buf[start], tok_len);
    out[tok_len] = '\0';
    return 1;
}

/* ---- Command dispatcher ---- */
static void cmd_help(void)
{
    respond("=== WS2812 VibeCode Commands ===");
    respond("mode <0-14>         Set display mode (see 'modes' for list)");
    respond("color <R> <G> <B>   Set base color (0-255 each)");
    respond("speed <0-255>       Set animation speed (0=slow, 255=fast)");
    respond("brightness <0-255>  Set global brightness (0=off, 255=full)");
    respond("status              Show current status");
    respond("modes               List all available modes");
    respond("help                This help");
}

static void cmd_modes(void)
{
    respond("=== Available LED Modes (0-14) ===");
    respond(" 0  OFF          All LEDs off");
    respond(" 1  STATIC       Solid color");
    respond(" 2  RAINBOW      Smooth hue rotation across matrix");
    respond(" 3  BREATHING    Fade in/out with gamma correction");
    respond(" 4  CHASE        Running light with fading trail");
    respond(" 5  SPARKLE      Random twinkling stars");
    respond(" 6  SNAKE        Snake animation with smooth movement");
    respond(" 7  WAVE         Sine wave across the matrix");
    respond(" 8  FIRE         Flame effect with random flickering");
    respond(" 9  AURORA       Flowing aurora borealis");
    respond("10  MATRIX       Matrix rain effect");
    respond("11  RIPPLE       Water ripple effect");
    respond("12  CONFETTI     Colorful confetti particles");
    respond("13  GRADIENT     Smooth gradient sweep");
    respond("14  COLOR_CYCLE  Cycle all LEDs through hues together");
}

static void cmd_mode(const char *arg)
{
    int m = atoi(arg);
    if (m >= 0 && m < (int)LED_MODE_COUNT) {
        led_mode_set((led_mode_t)m);
        char buf[64];
        snprintf(buf, sizeof(buf), "OK: Mode set to %s", led_mode_name((led_mode_t)m));
        respond(buf);
    } else {
        respond("ERR: Mode must be 0-14. Type 'modes' for list");
    }
}

static void cmd_color(const char *r_str, const char *g_str, const char *b_str)
{
    int r = atoi(r_str);
    int g = atoi(g_str);
    int b = atoi(b_str);
    if (r < 0 || r > 255 || g < 0 || g > 255 || b < 0 || b > 255) {
        respond("ERR: Color values must be 0-255");
        return;
    }
    ws2812_color_t c = {(uint8_t)r, (uint8_t)g, (uint8_t)b};
    led_mode_set_color(c);
    char buf[64];
    snprintf(buf, sizeof(buf), "OK: Color set to R=%d G=%d B=%d", r, g, b);
    respond(buf);
}

static void cmd_speed(const char *arg)
{
    int s = atoi(arg);
    if (s < 0 || s > 255) {
        respond("ERR: Speed must be 0-255");
        return;
    }
    led_mode_set_speed((uint8_t)s);
    char buf[64];
    snprintf(buf, sizeof(buf), "OK: Speed set to %d", s);
    respond(buf);
}

static void cmd_brightness(const char *arg)
{
    int b = atoi(arg);
    if (b < 0 || b > 255) {
        respond("ERR: Brightness must be 0-255");
        return;
    }
    led_mode_set_brightness((uint8_t)b);
    char buf[64];
    snprintf(buf, sizeof(buf), "OK: Brightness set to %d", b);
    respond(buf);
}

static void cmd_status(void)
{
    char buf[128];
    ws2812_color_t c = led_mode_get_color();
    snprintf(buf, sizeof(buf), "Mode=%s Speed=%d Brightness=%d Color=R%d G%d B%d",
             led_mode_name(led_mode_get()),
             led_mode_get_speed(),
             led_mode_get_brightness(),
             c.r, c.g, c.b);
    respond(buf);
}

/* ---- Public API: called from CDC receive callback ---- */
void CDC_Receive_Line(const char *line, uint32_t len)
{
    uint32_t pos = 0;
    char cmd[16];

    if (!get_token(line, len, &pos, cmd, sizeof(cmd))) {
        respond("ERR: Empty command. Type 'help'");
        return;
    }

    if (strcmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
        cmd_help();
    } else if (strcmp(cmd, "modes") == 0) {
        cmd_modes();
    } else if (strcmp(cmd, "mode") == 0 || strcmp(cmd, "m") == 0) {
        char arg[16];
        if (get_token(line, len, &pos, arg, sizeof(arg))) {
            cmd_mode(arg);
        } else {
            respond("ERR: Usage: mode <0-14>. Type 'modes' for list");
        }
    } else if (strcmp(cmd, "color") == 0 || strcmp(cmd, "c") == 0) {
        char r[8], g[8], b[8];
        if (get_token(line, len, &pos, r, sizeof(r)) &&
            get_token(line, len, &pos, g, sizeof(g)) &&
            get_token(line, len, &pos, b, sizeof(b))) {
            cmd_color(r, g, b);
        } else {
            respond("ERR: Usage: color <R> <G> <B>");
        }
    } else if (strcmp(cmd, "speed") == 0 || strcmp(cmd, "s") == 0) {
        char arg[16];
        if (get_token(line, len, &pos, arg, sizeof(arg))) {
            cmd_speed(arg);
        } else {
            respond("ERR: Usage: speed <0-255>");
        }
    } else if (strcmp(cmd, "brightness") == 0 || strcmp(cmd, "b") == 0) {
        char arg[16];
        if (get_token(line, len, &pos, arg, sizeof(arg))) {
            cmd_brightness(arg);
        } else {
            respond("ERR: Usage: brightness <0-255>");
        }
    } else if (strcmp(cmd, "status") == 0) {
        cmd_status();
    } else {
        respond("ERR: Unknown command. Type 'help'");
    }
}

void usb_cmd_init(void)
{
    /* Nothing to initialize (uses led_mode internally) */
}
