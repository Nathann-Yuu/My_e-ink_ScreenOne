#include "usb_console.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "bsp_epd_port.h"
#include "bsp_led.h"
#include "bsp_system.h"
#include "epd.h"
#include "epd_gfx.h"
#include "usb_device.h"
#include "usbd_cdc.h"
#include "usbd_cdc_if.h"
#include "usbd_def.h"

extern USBD_HandleTypeDef hUsbDeviceFS;

static char s_tx_buffer[384];
static uint8_t s_greeted;

int usb_printf(const char *fmt, ...)
{
    va_list ap;
    int len;
    USBD_CDC_HandleTypeDef *hcdc;

    if (hUsbDeviceFS.dev_state != USBD_STATE_CONFIGURED || hUsbDeviceFS.pClassData == NULL) {
        return -1;
    }

    hcdc = (USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData;

    uint32_t start = bsp_millis();
    while (hcdc->TxState != 0U) {
        if ((bsp_millis() - start) > 100U) {
            return -2;
        }
    }

    va_start(ap, fmt);
    len = vsnprintf(s_tx_buffer, sizeof(s_tx_buffer), fmt, ap);
    va_end(ap);

    if (len <= 0) {
        return len;
    }
    if (len > (int)sizeof(s_tx_buffer) - 1) {
        len = (int)sizeof(s_tx_buffer) - 1;
    }

    return (CDC_Transmit_FS((uint8_t *)s_tx_buffer, (uint16_t)len) == USBD_OK) ? len : -3;
}

void usb_console_init(void)
{
    MX_USB_Device_Init();
}

void usb_console_poll(void)
{
    if (!s_greeted && hUsbDeviceFS.dev_state == USBD_STATE_CONFIGURED) {
        s_greeted = 1U;
        usb_printf("\r\n=== E-Ink 2.13 console ===\r\nType 'help' for commands.\r\n> ");
    }

    CDC_Process();
}

static void cmd_help(void)
{
    usb_printf("help                 Show this help\r\n");
    usb_printf("status               Panel, rotation, BUSY and uptime\r\n");
    usb_printf("busy                 Read BUSY pin (1 = busy)\r\n");
    usb_printf("busytest [ms]        Sample BUSY with pull-up (default 5000)\r\n");
    usb_printf("pin <name> <0|1>      Drive sck/sda/dc/cs/rst manually\r\n");
    usb_printf("demo                 Draw demo image and refresh\r\n");
    usb_printf("checker              Draw checkerboard and refresh\r\n");
    usb_printf("flash                Alternate full black/white refreshes x3\r\n");
    usb_printf("dcinv <0|1>          Invert D/C# level\r\n");
    usb_printf("tune                 Run voltage/VCOM tuning sweep\r\n");
    usb_printf("vcom <hex>           Set VCOM register (0x2C) while running\r\n");
    usb_printf("volt <g> <a> <b> <c> Set gate 0x03 + source 0x04 a/b/c\r\n");
    usb_printf("csburst <0|1>        CS per byte (0) or held for whole burst (1)\r\n");
    usb_printf("inv <0|1>            Complement image bytes (panel shows RAM 1 as black)\r\n");
    usb_printf("wire3 <0|1>          3-wire SPI: D/C as 9th bit (1) or 4-wire (0)\r\n");
    usb_printf("rstinv <0|1>         Invert RST polarity\r\n");
    usb_printf("spimode <0..3>       SPI mode (CPOL/CPHA)\r\n");
    usb_printf("scan                 Sweep interface/controller combos with black test\r\n");
    usb_printf("split                Left half black / right half white (RAM landing test)\r\n");
    usb_printf("sweep                VCOM full-range sweep with black/white refreshes\r\n");
    usb_printf("dual                 Write both RAM banks, try update codes C7/C4/FF\r\n");
    usb_printf("clear [b|w]          Fill screen black or white\r\n");
    usb_printf("text <x> <y> <size> <string>\r\n");
    usb_printf("rect <x> <y> <w> <h> [fill]\r\n");
    usb_printf("flush                Send framebuffer to panel\r\n");
    usb_printf("probe [b|w]          Load solid image and trace BUSY\r\n");
    usb_printf("wr <cmd> [hex...]    Send a raw command with optional data\r\n");
    usb_printf("rd <cmd> [n]         Send a raw command and read n bytes\r\n");
    usb_printf("init | part          Full or partial refresh init\r\n");
    usb_printf("v1|v2|v3|v4          Panel profile: SSD1675 / SSD1680-LUT / UC8151 / SSD1680-OTP\r\n");
    usb_printf("b73                  GxEPD2 GDEH0213B73 profile (90-byte LUT + power-on)\r\n");
    usb_printf("hs                   Hanshow HINK-E0213A04 factory LUT (0xC7 refresh)\r\n");
    usb_printf("hc                   HanshowClock driver profile (29-byte LUT, 0x21)\r\n");
    usb_printf("rot <0|90|180|270>   Set logical rotation\r\n");
    usb_printf("sleep                Put panel into deep sleep\r\n");
    usb_printf("led <0|1|blink>      Control the PC6 LED\r\n");
    usb_printf("reboot               Reset the MCU\r\n");
}

static void draw_checker(void)
{
    int16_t w = (int16_t)epd_gfx_width();
    int16_t h = (int16_t)epd_gfx_height();

    epd_gfx_clear(EPD_COLOR_WHITE);
    for (int16_t y = 0; y < h; y += 32) {
        for (int16_t x = 0; x < w; x += 32) {
            if ((((x / 32) + (y / 32)) & 1) != 0) {
                epd_gfx_fill_rect(x, y, 32, 32, EPD_COLOR_BLACK);
            }
        }
    }
}

static void cmd_tune(void)
{
    static const struct {
        const char *name;
        uint8_t vcom;
        uint8_t gate;
        uint8_t vsh;
        uint8_t vsh2;
        uint8_t vsl;
        uint8_t set_volt;
    } steps[] = {
        { "0 VCOM=A8, OTP voltages", 0xA8, 0x00, 0x00, 0x00, 0x00, 0 },
        { "1 VCOM=36, gate=17 src=41/00/32", 0x36, 0x17, 0x41, 0x00, 0x32, 1 },
        { "2 VCOM=7C, gate=17 src=41/00/32", 0x7C, 0x17, 0x41, 0x00, 0x32, 1 },
        { "3 VCOM=A8, gate=17 src=41/00/32", 0xA8, 0x17, 0x41, 0x00, 0x32, 1 },
        { "4 VCOM=A8, gate=15 src=41/A8/32", 0xA8, 0x15, 0x41, 0xA8, 0x32, 1 },
        { "5 VCOM=55, gate=17 src=41/00/32", 0x55, 0x17, 0x41, 0x00, 0x32, 1 },
    };

    for (uint32_t i = 0U; i < sizeof(steps) / sizeof(steps[0]); i++) {
        uint8_t vcom = steps[i].vcom;

        epd_raw_write(0x2C, &vcom, 1U);
        if (steps[i].set_volt != 0U) {
            uint8_t gate = steps[i].gate;
            uint8_t src[3] = { steps[i].vsh, steps[i].vsh2, steps[i].vsl };

            epd_raw_write(0x03, &gate, 1U);
            epd_raw_write(0x04, src, 3U);
        }

        usb_printf("TUNE step %s\r\n", steps[i].name);
        draw_checker();
        epd_gfx_flush();
        bsp_delay_ms(3000U);
    }
    usb_printf("TUNE done: tell me which step had the deepest black\r\n");
}

static void cmd_flash(void)
{
    for (uint32_t i = 0U; i < 3U; i++) {
        usb_printf("FLASH black %lu\r\n", (unsigned long)(i + 1U));
        epd_gfx_clear(EPD_COLOR_BLACK);
        epd_gfx_flush();
        bsp_delay_ms(3000U);

        usb_printf("FLASH white %lu\r\n", (unsigned long)(i + 1U));
        epd_gfx_clear(EPD_COLOR_WHITE);
        epd_gfx_flush();
        bsp_delay_ms(3000U);
    }
    usb_printf("FLASH done\r\n");
}

typedef struct {
    const char *name;
    epd_panel_t panel;
    uint8_t dc_inv;
    uint8_t rst_inv;
    uint8_t spi_mode;
    uint8_t cs_burst;
} scan_step_t;

static const scan_step_t s_scan_steps[] = {
    { "V2 baseline (CS per byte)", EPD_PANEL_V2,  0U, 0U, 0U, 0U },
    { "V2 CS held per transaction", EPD_PANEL_V2, 0U, 0U, 0U, 1U },
    { "V2 DC inverted",            EPD_PANEL_V2,  1U, 0U, 0U, 0U },
    { "V2 RST inverted",           EPD_PANEL_V2,  0U, 1U, 0U, 0U },
    { "V2 DC+RST inverted",        EPD_PANEL_V2,  1U, 1U, 0U, 0U },
    { "V2 SPI mode 1",             EPD_PANEL_V2,  0U, 0U, 1U, 0U },
    { "V2 SPI mode 3",             EPD_PANEL_V2,  0U, 0U, 3U, 0U },
    { "V2 DC inv + SPI mode 3",    EPD_PANEL_V2,  1U, 0U, 3U, 0U },
    { "V1 SSD1675 30B LUT",        EPD_PANEL_V1,  0U, 0U, 0U, 0U },
    { "V1 RST inverted",           EPD_PANEL_V1,  0U, 1U, 0U, 0U },
    { "B73 100B LUT",              EPD_PANEL_B73, 0U, 0U, 0U, 0U },
    { "B73 RST inverted",          EPD_PANEL_B73, 0U, 1U, 0U, 0U },
    { "V4 OTP 0xF7",               EPD_PANEL_V4,  0U, 0U, 0U, 0U },
    { "V4 OTP RST inverted",       EPD_PANEL_V4,  0U, 1U, 0U, 0U },
    { "V3 153B waveform",          EPD_PANEL_V3,  0U, 0U, 0U, 0U },
    { "HS Hanshow factory LUT",    EPD_PANEL_HS,  0U, 0U, 0U, 0U },
    { "HS Hanshow CS held",        EPD_PANEL_HS,  0U, 0U, 0U, 1U },
    { "HC HanshowClock driver",    EPD_PANEL_HC,  0U, 0U, 0U, 0U },
};

static void cmd_scan(void)
{
    const uint32_t total = (uint32_t)(sizeof(s_scan_steps) / sizeof(s_scan_steps[0]));

    for (uint32_t i = 0U; i < total; i++) {
        const scan_step_t *s = &s_scan_steps[i];
        uint32_t start;

        bsp_epd_port_set_dc_invert(s->dc_inv);
        bsp_epd_port_set_rst_invert(s->rst_inv);
        bsp_epd_port_set_spi_mode(s->spi_mode);
        bsp_epd_port_set_cs_burst(s->cs_burst);
        epd_set_panel(s->panel);

        usb_printf("SCAN %lu/%lu %s\r\n", (unsigned long)(i + 1U),
                   (unsigned long)total, s->name);

        epd_init(EPD_REFRESH_FULL);
        epd_gfx_clear(EPD_COLOR_BLACK);
        start = bsp_millis();
        epd_gfx_flush();
        usb_printf("  %lu ms, BUSY=%u\r\n",
                   (unsigned long)(bsp_millis() - start),
                   (unsigned)bsp_epd_port_busy());
        bsp_delay_ms(2500U);
    }

    bsp_epd_port_set_dc_invert(0U);
    bsp_epd_port_set_rst_invert(0U);
    bsp_epd_port_set_spi_mode(0U);
    bsp_epd_port_set_cs_burst(0U);
    epd_set_panel(EPD_PANEL_V2);
    usb_printf("SCAN done: note the step that showed solid black\r\n");
}

static void draw_split(void)
{
    int16_t w = (int16_t)epd_gfx_width();
    int16_t h = (int16_t)epd_gfx_height();

    epd_gfx_clear(EPD_COLOR_WHITE);
    epd_gfx_fill_rect(0, 0, (int16_t)(w / 2), h, EPD_COLOR_BLACK);
}

static void sweep_flash_pair(const char *label)
{
    uint32_t start;

    epd_gfx_clear(EPD_COLOR_BLACK);
    start = bsp_millis();
    epd_gfx_flush();
    usb_printf("  %s black %lu ms\r\n", label, (unsigned long)(bsp_millis() - start));
    bsp_delay_ms(1000U);

    epd_gfx_clear(EPD_COLOR_WHITE);
    start = bsp_millis();
    epd_gfx_flush();
    usb_printf("  %s white %lu ms\r\n", label, (unsigned long)(bsp_millis() - start));
    bsp_delay_ms(600U);
}

static void cmd_sweep(void)
{
    static const uint8_t vcoms[] = { 0x40, 0x60, 0x80, 0x90, 0xA0, 0xB0, 0xC0, 0xE0 };
    static const uint8_t gates[] = { 0x0B, 0x0F, 0x13, 0x17, 0x1F };
    char label[24];

    epd_set_panel(EPD_PANEL_HC);
    usb_printf("SWEEP HC init\r\n");
    epd_init(EPD_REFRESH_FULL);

    for (uint32_t i = 0U; i < sizeof(vcoms) / sizeof(vcoms[0]); i++) {
        uint8_t vcom = vcoms[i];

        epd_raw_write(0x2C, &vcom, 1U);
        snprintf(label, sizeof(label), "HC vcom=%02X", vcom);
        usb_printf("SWEEP %s\r\n", label);
        sweep_flash_pair(label);
    }

    for (uint32_t i = 0U; i < sizeof(gates) / sizeof(gates[0]); i++) {
        uint8_t gate_width = gates[i];

        epd_raw_write(0x3B, &gate_width, 1U);
        snprintf(label, sizeof(label), "HC gateW=%02X", gate_width);
        usb_printf("SWEEP %s\r\n", label);
        sweep_flash_pair(label);
    }

    {
        uint8_t vcom = 0xA0;
        uint8_t gate_width = 0x13;

        epd_raw_write(0x2C, &vcom, 1U);
        epd_raw_write(0x3B, &gate_width, 1U);
        epd_gfx_clear(EPD_COLOR_BLACK);
        for (uint32_t k = 1U; k <= 3U; k++) {
            uint32_t start = bsp_millis();

            epd_gfx_flush();
            usb_printf("SWEEP HC repeat black %lu %lu ms\r\n",
                       (unsigned long)k, (unsigned long)(bsp_millis() - start));
            bsp_delay_ms(800U);
        }
    }

    epd_set_panel(EPD_PANEL_HS);
    usb_printf("SWEEP done: note the line with the darkest image area\r\n");
}

static void cmd_dual(void)
{
    static const uint8_t codes[] = { 0xC7, 0xC4, 0xFF };

    for (uint32_t i = 0U; i < sizeof(codes) / sizeof(codes[0]); i++) {
        uint32_t start;

        epd_gfx_clear(EPD_COLOR_BLACK);
        start = bsp_millis();
        epd_display_dual(epd_gfx_framebuffer(), codes[i]);
        usb_printf("DUAL %02X black %lu ms\r\n", codes[i],
                   (unsigned long)(bsp_millis() - start));
        bsp_delay_ms(1200U);

        epd_gfx_clear(EPD_COLOR_WHITE);
        start = bsp_millis();
        epd_display_dual(epd_gfx_framebuffer(), codes[i]);
        usb_printf("DUAL %02X white %lu ms\r\n", codes[i],
                   (unsigned long)(bsp_millis() - start));
        bsp_delay_ms(800U);
    }
    usb_printf("DUAL done: note any line where the panel turned black\r\n");
}

static void cmd_vcom(char *args)
{
    unsigned value;

    if (sscanf(args, "%x", &value) == 1) {
        uint8_t data = (uint8_t)value;
        epd_raw_write(0x2C, &data, 1U);
        usb_printf("OK: VCOM=0x%02X\r\n", data);
    } else {
        usb_printf("ERR: usage vcom <hex>\r\n");
    }
}

static void cmd_volt(char *args)
{
    unsigned gate;
    unsigned vsh;
    unsigned vsh2;
    unsigned vsl;

    if (sscanf(args, "%x %x %x %x", &gate, &vsh, &vsh2, &vsl) == 4) {
        uint8_t gate_data = (uint8_t)gate;
        uint8_t src[3] = { (uint8_t)vsh, (uint8_t)vsh2, (uint8_t)vsl };

        epd_raw_write(0x03, &gate_data, 1U);
        epd_raw_write(0x04, src, 3U);
        usb_printf("OK: gate=0x%02X src=%02X/%02X/%02X\r\n",
                   gate_data, src[0], src[1], src[2]);
    } else {
        usb_printf("ERR: usage volt <gate> <vsh> <vsh2> <vsl> (hex)\r\n");
    }
}

static const char *panel_name(void)
{
    switch (epd_panel()) {
    case EPD_PANEL_V1:
        return "V1/SSD1675";
    case EPD_PANEL_V3:
        return "V3/UC8151";
    case EPD_PANEL_V4:
        return "V4/SSD1680-OTP";
    case EPD_PANEL_B73:
        return "B73/GDEH0213B73";
    case EPD_PANEL_HS:
        return "HS/Hanshow";
    case EPD_PANEL_HC:
        return "HC/HanshowClock";
    case EPD_PANEL_V2:
    default:
        return "V2/SSD1680-LUT";
    }
}

static void cmd_status(void)
{
    usb_printf("EPD %u x %u (logical %u x %u), rot=%u, %s\r\n",
               (unsigned)epd_width(), (unsigned)epd_height(),
               (unsigned)epd_gfx_width(), (unsigned)epd_gfx_height(),
               (unsigned)epd_gfx_rotation(), panel_name());
    usb_printf("BUSY=%u  uptime=%lu ms  LED=%u\r\n",
               (unsigned)bsp_epd_port_busy(),
               (unsigned long)bsp_millis(),
               (unsigned)bsp_led_get());
    usb_printf("IF: dc_inv=%u rst_inv=%u spi_mode=%u cs_burst=%u wire3=%u\r\n",
               (unsigned)bsp_epd_port_dc_invert(),
               (unsigned)bsp_epd_port_rst_invert(),
               (unsigned)bsp_epd_port_spi_mode(),
               (unsigned)bsp_epd_port_cs_burst(),
               (unsigned)bsp_epd_port_wire3());
    usb_printf("DATA: inv=%u\r\n", (unsigned)epd_data_invert());
}

static void cmd_busytest(char *args)
{
    uint32_t ms = (uint32_t)atoi(args);
    uint32_t low = 0U;
    uint32_t transitions = 0U;
    uint32_t samples = 0U;
    uint32_t start;
    uint8_t prev;

    if (ms == 0U) {
        ms = 5000U;
    }
    if (ms > 20000U) {
        ms = 20000U;
    }

    bsp_epd_port_busy_pullup(1U);
    prev = bsp_epd_port_busy();
    start = bsp_millis();

    while ((bsp_millis() - start) < ms) {
        uint8_t value = bsp_epd_port_busy();
        if (value == 0U) {
            low++;
        }
        if (value != prev) {
            transitions++;
            prev = value;
        }
        samples++;
        bsp_delay_us(200U);
    }

    bsp_epd_port_busy_pullup(0U);

    usb_printf("BUSYTEST %lu ms: samples=%lu low=%lu transitions=%lu final=%u\r\n",
               (unsigned long)ms, (unsigned long)samples, (unsigned long)low,
               (unsigned long)transitions, (unsigned)bsp_epd_port_busy());
}

static void cmd_pin(char *args)
{
    char name[8];
    int level;

    if (sscanf(args, "%7s %d", name, &level) == 2) {
        uint8_t id;

        if (strcmp(name, "sck") == 0) {
            id = 0U;
        } else if (strcmp(name, "sda") == 0) {
            id = 1U;
        } else if (strcmp(name, "dc") == 0) {
            id = 2U;
        } else if (strcmp(name, "cs") == 0) {
            id = 3U;
        } else if (strcmp(name, "rst") == 0) {
            id = 4U;
        } else {
            usb_printf("ERR: name must be sck/sda/dc/cs/rst\r\n");
            return;
        }

        bsp_epd_port_debug_pin(id, (uint8_t)(level != 0));
        usb_printf("OK: %s=%d (run 'init' to restore SPI)\r\n", name, level);
    } else {
        usb_printf("ERR: usage pin <sck|sda|dc|cs|rst> <0|1>\r\n");
    }
}

static void cmd_text(char *args)
{
    int x;
    int y;
    int scale;
    char text[96];

    if (sscanf(args, "%d %d %d %95[^\r\n]", &x, &y, &scale, text) == 4) {
        epd_gfx_string((int16_t)x, (int16_t)y, text, EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, (uint8_t)scale);
        usb_printf("OK: text queued, send 'flush'\r\n");
    } else {
        usb_printf("ERR: usage text <x> <y> <size> <string>\r\n");
    }
}

static void cmd_rect(char *args)
{
    int x;
    int y;
    int w;
    int h;
    int fill = 0;

    if (sscanf(args, "%d %d %d %d %d", &x, &y, &w, &h, &fill) >= 4) {
        if (fill != 0) {
            epd_gfx_fill_rect((int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, EPD_COLOR_BLACK);
        } else {
            epd_gfx_rect((int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, EPD_COLOR_BLACK);
        }
        usb_printf("OK: rect queued, send 'flush'\r\n");
    } else {
        usb_printf("ERR: usage rect <x> <y> <w> <h> [fill]\r\n");
    }
}

static void cmd_probe(char *args)
{
    uint32_t low = 0U;
    uint32_t high = 0U;
    uint32_t samples = 0U;
    uint32_t transitions = 0U;
    uint32_t times[8];
    uint8_t levels[8];
    uint32_t start;
    uint8_t prev;
    uint8_t value = 0x00U;

    if (*args == 'w' || *args == 'W') {
        value = 0xFFU;
    }

    epd_probe_begin(value);
    start = bsp_millis();
    epd_probe_refresh();
    prev = bsp_epd_port_busy();

    while ((bsp_millis() - start) < 15000U) {
        uint8_t v = bsp_epd_port_busy();

        if (v != 0U) {
            high++;
        } else {
            low++;
        }
        if (v != prev) {
            if (transitions < 8U) {
                times[transitions] = bsp_millis() - start;
                levels[transitions] = v;
            }
            transitions++;
            prev = v;
        }
        samples++;
        bsp_delay_us(500U);
    }

    usb_printf("PROBE %s: samples=%lu low=%lu high=%lu trans=%lu final=%u\r\n",
               value != 0U ? "white" : "black",
               (unsigned long)samples, (unsigned long)low, (unsigned long)high,
               (unsigned long)transitions, (unsigned)bsp_epd_port_busy());

    for (uint32_t i = 0U; i < transitions && i < 8U; i++) {
        usb_printf("  %lu ms -> %u\r\n", (unsigned long)times[i], (unsigned)levels[i]);
    }
}

static void cmd_wr(char *args)
{
    unsigned values[17];
    uint8_t data[16];
    int count = 0;
    char *p = args;

    while (*p != '\0' && count < 17) {
        char *end;
        unsigned long v = strtoul(p, &end, 16);

        if (end == p) {
            break;
        }
        values[count++] = (unsigned)v;
        p = end;
        while (*p == ' ' || *p == '\t') {
            p++;
        }
    }

    if (count == 0) {
        usb_printf("ERR: usage wr <cmd> [hex data...]\r\n");
        return;
    }

    for (int i = 1; i < count; i++) {
        data[i - 1] = (uint8_t)values[i];
    }

    epd_raw_write((uint8_t)values[0], data, (uint32_t)(count - 1));
    usb_printf("OK: cmd %02X + %d data\r\n", values[0] & 0xFF, count - 1);
}

static void cmd_rd(char *args)
{
    unsigned cmd;
    unsigned n = 1U;
    uint8_t buffer[16];

    if (sscanf(args, "%x %u", &cmd, &n) < 1) {
        usb_printf("ERR: usage rd <cmd> [n]\r\n");
        return;
    }
    if (n == 0U) {
        n = 1U;
    }
    if (n > 16U) {
        n = 16U;
    }

    epd_raw_read((uint8_t)cmd, buffer, n);

    usb_printf("RD %02X:", cmd & 0xFF);
    for (unsigned i = 0U; i < n; i++) {
        usb_printf(" %02X", buffer[i]);
    }
    usb_printf("\r\n");
}

void CDC_Receive_Line(const char *line, uint32_t len)
{
    char buffer[160];
    char *cmd;
    char *args;

    if (len >= sizeof(buffer)) {
        len = sizeof(buffer) - 1U;
    }
    memcpy(buffer, line, len);
    buffer[len] = '\0';

    cmd = buffer;
    while (*cmd == ' ' || *cmd == '\t') {
        cmd++;
    }
    if (*cmd == '\0') {
        return;
    }

    args = cmd;
    while (*args != '\0' && *args != ' ' && *args != '\t') {
        args++;
    }
    if (*args != '\0') {
        *args = '\0';
        args++;
        while (*args == ' ' || *args == '\t') {
            args++;
        }
    }

    if (strcmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
        cmd_help();
    } else if (strcmp(cmd, "status") == 0) {
        cmd_status();
    } else if (strcmp(cmd, "busy") == 0) {
        usb_printf("BUSY=%u\r\n", (unsigned)bsp_epd_port_busy());
    } else if (strcmp(cmd, "busytest") == 0) {
        cmd_busytest(args);
    } else if (strcmp(cmd, "pin") == 0) {
        cmd_pin(args);
    } else if (strcmp(cmd, "demo") == 0) {
        app_draw_demo();
        epd_gfx_flush();
        usb_printf("OK: demo refreshed\r\n");
    } else if (strcmp(cmd, "checker") == 0) {
        draw_checker();
        epd_gfx_flush();
        usb_printf("OK: checker refreshed\r\n");
    } else if (strcmp(cmd, "tune") == 0) {
        cmd_tune();
    } else if (strcmp(cmd, "flash") == 0) {
        cmd_flash();
    } else if (strcmp(cmd, "dcinv") == 0) {
        uint8_t enable = (*args == '1') ? 1U : 0U;
        bsp_epd_port_set_dc_invert(enable);
        usb_printf("OK: DC %s\r\n", enable ? "inverted" : "normal");
    } else if (strcmp(cmd, "vcom") == 0) {
        cmd_vcom(args);
    } else if (strcmp(cmd, "volt") == 0) {
        cmd_volt(args);
    } else if (strcmp(cmd, "csburst") == 0) {
        uint8_t enable = (*args == '0') ? 0U : 1U;
        bsp_epd_port_set_cs_burst(enable);
        usb_printf("OK: CS %s\r\n", enable ? "held for burst" : "pulsed per byte");
    } else if (strcmp(cmd, "inv") == 0) {
        uint8_t enable = (*args == '0') ? 0U : 1U;
        epd_set_data_invert(enable);
        usb_printf("OK: image data %s\r\n", enable ? "complemented" : "raw");
    } else if (strcmp(cmd, "wire3") == 0) {
        uint8_t enable = (*args == '1') ? 1U : 0U;
        bsp_epd_port_set_wire3(enable);
        usb_printf("OK: %s SPI (re-run init)\r\n", enable ? "3-wire" : "4-wire");
    } else if (strcmp(cmd, "rstinv") == 0) {
        uint8_t enable = (*args == '1') ? 1U : 0U;
        bsp_epd_port_set_rst_invert(enable);
        usb_printf("OK: RST %s (re-run init)\r\n", enable ? "inverted" : "normal");
    } else if (strcmp(cmd, "spimode") == 0) {
        int mode = atoi(args);
        if (mode >= 0 && mode <= 3) {
            bsp_epd_port_set_spi_mode((uint8_t)mode);
            usb_printf("OK: SPI mode %d (re-run init)\r\n", mode);
        } else {
            usb_printf("ERR: usage spimode <0..3>\r\n");
        }
    } else if (strcmp(cmd, "scan") == 0) {
        cmd_scan();
    } else if (strcmp(cmd, "split") == 0) {
        uint32_t start;

        draw_split();
        start = bsp_millis();
        epd_gfx_flush();
        usb_printf("OK: split refreshed in %lu ms\r\n", (unsigned long)(bsp_millis() - start));
    } else if (strcmp(cmd, "sweep") == 0) {
        cmd_sweep();
    } else if (strcmp(cmd, "dual") == 0) {
        cmd_dual();
    } else if (strcmp(cmd, "clear") == 0) {
        uint8_t color = EPD_COLOR_WHITE;
        if (*args == 'b' || *args == 'B' || *args == '0') {
            color = EPD_COLOR_BLACK;
        }
        epd_gfx_clear(color);
        epd_gfx_flush();
        usb_printf("OK: cleared %s\r\n", color == EPD_COLOR_BLACK ? "black" : "white");
    } else if (strcmp(cmd, "text") == 0) {
        cmd_text(args);
    } else if (strcmp(cmd, "rect") == 0) {
        cmd_rect(args);
    } else if (strcmp(cmd, "flush") == 0) {
        epd_gfx_flush();
        usb_printf("OK: refreshed\r\n");
    } else if (strcmp(cmd, "probe") == 0) {
        cmd_probe(args);
    } else if (strcmp(cmd, "wr") == 0) {
        cmd_wr(args);
    } else if (strcmp(cmd, "rd") == 0) {
        cmd_rd(args);
    } else if (strcmp(cmd, "init") == 0) {
        usb_printf("init full...\r\n");
        epd_init(EPD_REFRESH_FULL);
        usb_printf("OK: full init, BUSY=%u\r\n", (unsigned)bsp_epd_port_busy());
    } else if (strcmp(cmd, "part") == 0) {
        usb_printf("init partial...\r\n");
        epd_init(EPD_REFRESH_PARTIAL);
        usb_printf("OK: partial init, BUSY=%u\r\n", (unsigned)bsp_epd_port_busy());
    } else if (strcmp(cmd, "b73") == 0) {
        epd_set_panel(EPD_PANEL_B73);
        usb_printf("init %s...\r\n", panel_name());
        epd_init(EPD_REFRESH_FULL);
        usb_printf("OK: %s init, BUSY=%u\r\n", panel_name(), (unsigned)bsp_epd_port_busy());
    } else if (strcmp(cmd, "hs") == 0) {
        epd_set_panel(EPD_PANEL_HS);
        usb_printf("init %s...\r\n", panel_name());
        epd_init(EPD_REFRESH_FULL);
        usb_printf("OK: %s init, BUSY=%u\r\n", panel_name(), (unsigned)bsp_epd_port_busy());
    } else if (strcmp(cmd, "hc") == 0) {
        epd_set_panel(EPD_PANEL_HC);
        usb_printf("init %s...\r\n", panel_name());
        epd_init(EPD_REFRESH_FULL);
        usb_printf("OK: %s init, BUSY=%u\r\n", panel_name(), (unsigned)bsp_epd_port_busy());
    } else if (cmd[0] == 'v' && cmd[2] == '\0' && cmd[1] >= '1' && cmd[1] <= '4') {
        switch (cmd[1]) {
        case '1':
            epd_set_panel(EPD_PANEL_V1);
            break;
        case '2':
            epd_set_panel(EPD_PANEL_V2);
            break;
        case '3':
            epd_set_panel(EPD_PANEL_V3);
            break;
        default:
            epd_set_panel(EPD_PANEL_V4);
            break;
        }
        usb_printf("init %s...\r\n", panel_name());
        epd_init(EPD_REFRESH_FULL);
        usb_printf("OK: %s init, BUSY=%u\r\n", panel_name(), (unsigned)bsp_epd_port_busy());
    } else if (strcmp(cmd, "rot") == 0) {
        int rotation = atoi(args);
        if (rotation == 0 || rotation == 90 || rotation == 180 || rotation == 270) {
            epd_gfx_set_rotation((epd_rotation_t)rotation);
            usb_printf("OK: rot=%d, %u x %u\r\n", rotation,
                       (unsigned)epd_gfx_width(), (unsigned)epd_gfx_height());
        } else {
            usb_printf("ERR: rotation must be 0, 90, 180 or 270\r\n");
        }
    } else if (strcmp(cmd, "sleep") == 0) {
        epd_sleep();
        usb_printf("OK: panel asleep\r\n");
    } else if (strcmp(cmd, "led") == 0) {
        if (strcmp(args, "blink") == 0) {
            bsp_led_set((uint8_t)!bsp_led_get());
            usb_printf("OK: LED toggled\r\n");
        } else {
            bsp_led_set((uint8_t)(atoi(args) != 0));
            usb_printf("OK: LED=%u\r\n", (unsigned)bsp_led_get());
        }
    } else if (strcmp(cmd, "reboot") == 0) {
        usb_printf("rebooting...\r\n");
        bsp_delay_ms(20U);
        NVIC_SystemReset();
    } else {
        usb_printf("ERR: unknown command '%s', type 'help'\r\n", cmd);
    }

    usb_printf("> ");
}