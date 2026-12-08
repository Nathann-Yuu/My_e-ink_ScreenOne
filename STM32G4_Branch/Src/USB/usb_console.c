/**
 * @file  usb_console.c
 * @brief USB CDC 虚拟串口命令行：图文显示接口与调测入口。
 *
 * 协议：ASCII 文本，命令以 CR/LF 结尾，每条命令回一段以 "EPD> " 结尾的
 * 应答（分帧标记不能出现在应答正文里）。完整说明见 Doc/串口显示协议.md。
 *
 * 命令分两级：
 * - 默认编译：绘图、图像上传、时钟、极性、旋转等应用命令；
 * - EPD_CONSOLE_DIAG=1 才编译：原始寄存器读写、profile 切换等调测命令。
 *
 * 绘图命令只改 framebuffer，flush/end 才真正刷屏（约 6.2 s）；时钟运行时
 * 收到任何绘图/刷新命令会自动停表，避免两方争用屏幕。
 */
#include "usb_console.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "bsp_epd_port.h"
#include "bsp_led.h"
#include "bsp_system.h"
#include "clock.h"
#include "display.h"
#include "epd.h"
#include "epd_gfx.h"
#include "usb_device.h"
#include "usbd_cdc.h"
#include "usbd_cdc_if.h"
#include "usbd_def.h"

extern USBD_HandleTypeDef hUsbDeviceFS;

static char s_tx_buffer[384];
static uint8_t s_greeted;

/* 最近一次图像上传的几何参数，供 "end" 的应答使用。 */
static int16_t s_up_x;
static int16_t s_up_y;
static int16_t s_up_w;
static int16_t s_up_h;

/**
 * @brief 格式化输出到 CDC 虚拟串口。
 *
 * USB 未枚举完成或没有发送缓冲时直接丢弃并返回负值——控制台输出
 * 不能阻塞主循环，也不能在这里等待。
 */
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

/**
 * @brief 启动 USB Device（CDC 虚拟串口）。
 */
void usb_console_init(void)
{
    MX_USB_Device_Init();
}

/**
 * @brief 主循环轮询：首次枚举完成后打印横幅，并处理接收队列。
 */
void usb_console_poll(void)
{
    if (!s_greeted && hUsbDeviceFS.dev_state == USBD_STATE_CONFIGURED) {
        s_greeted = 1U;
        usb_printf("\r\n=== E-Ink 2.13 console ===\r\nType 'help' for commands.\r\nEPD> ");
    }

    CDC_Process();
}

/**
 * @brief 打印命令帮助（调测命令只在 EPD_CONSOLE_DIAG 构建中出现）。
 */
static void cmd_help(void)
{
    usb_printf("help | ?                 Show this help\r\n");
    usb_printf("status                   Panel, rotation, BUSY, framebuffer state\r\n");
    usb_printf("dump                     Framebuffer as hex, 32 bytes per line\r\n");
    usb_printf("demo                     Draw the boot demo and refresh\r\n");
    usb_printf("clear [b|w]              Fill the framebuffer black or white\r\n");
    usb_printf("text <x> <y> <size> <s>  Draw text, ASCII + baked Chinese (size 1..8)\r\n");
    usb_printf("rect <x> <y> <w> <h> [f] Draw a rectangle (f=1 filled)\r\n");
    usb_printf("img <x> <y> <w> <h> [fg] [bg] [clear]\r\n");
    usb_printf("                         Start a 1-bpp image upload; clear=1 empties the page first\r\n");
    usb_printf("data <hex bytes>         Append payload (row-major, MSB first)\r\n");
    usb_printf("end                      Finish the upload and refresh\r\n");
    usb_printf("abort                    Discard the upload in progress\r\n");
    usb_printf("flush                    Send the framebuffer to the panel\r\n");
    usb_printf("pbase                    Write both RAM banks + full refresh (baseline)\r\n");
    usb_printf("pflush                   Partial refresh against that baseline\r\n");
    usb_printf("inv <0|1>                Panel polarity: complement image bytes\r\n");
    usb_printf("clock [HH:MM]            Clock page, 1 Hz partial refresh\r\n");
    usb_printf("clock stop               Stop the clock\r\n");
    usb_printf("rot <0|90|180|270>       Logical rotation\r\n");
    usb_printf("led <0|1>                PC6 LED\r\n");
    usb_printf("reboot                   Reset the MCU\r\n");
    usb_printf("Drawing commands only touch the framebuffer; one 'flush' or 'end'\r\n");
    usb_printf("costs one refresh (~6 s).\r\n");
#if EPD_CONSOLE_DIAG
    usb_printf("--- diagnostics ---\r\n");
    usb_printf("busy                     Read BUSY pin (1 = busy)\r\n");
    usb_printf("flash                    Alternate black/white refreshes x3\r\n");
    usb_printf("checker                  Checkerboard test pattern\r\n");
    usb_printf("split                    Left half black, right half white\r\n");
    usb_printf("probe [b|w]              Load solid image and trace BUSY\r\n");
    usb_printf("inv <0|1>                Complement image bytes\r\n");
    usb_printf("csburst <0|1>            CS per byte (0) or held per burst (1)\r\n");
    usb_printf("vcom <hex>               Write VCOM register (0x2C)\r\n");
    usb_printf("wr <cmd> [hex...]        Raw command write (max 16 data bytes)\r\n");
    usb_printf("init | part              Full or partial re-init\r\n");
    usb_printf("hs | hc | v1..v4 | b73   Select panel profile\r\n");
    usb_printf("sleep                    Panel deep sleep\r\n");
#else
    usb_printf("(diagnostic commands disabled: build with -DEPD_CONSOLE_DIAG=1)\r\n");
#endif
}

/**
 * @brief 当前 profile 的可读名称（status 输出用）。
 */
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

/**
 * @brief 打印面板/旋转/BUSY/framebuffer/图像上传/时钟状态。
 */
static void cmd_status(void)
{
    usb_printf("EPD %u x %u (logical %u x %u), rot=%u, %s\r\n",
               (unsigned)epd_width(), (unsigned)epd_height(),
               (unsigned)epd_gfx_width(), (unsigned)epd_gfx_height(),
               (unsigned)epd_gfx_rotation(), panel_name());
    usb_printf("BUSY=%u  uptime=%lu ms  LED=%u  inv=%u\r\n",
               (unsigned)bsp_epd_port_busy(),
               (unsigned long)bsp_millis(),
               (unsigned)bsp_led_get(),
               (unsigned)epd_data_invert());
    usb_printf("framebuffer: %s\r\n", epd_gfx_dirty() ? "dirty" : "in sync");
    if (display_image_active()) {
        usb_printf("image: %lu/%lu bytes, crc=%08lX\r\n",
                   (unsigned long)display_image_received(),
                   (unsigned long)display_image_total(),
                   (unsigned long)display_image_crc());
    } else {
        usb_printf("image: idle\r\n");
    }
    if (clock_running()) {
        int hh;
        int mm;
        int ss;

        clock_now(&hh, &mm, &ss);
        usb_printf("clock: %02d:%02d:%02d ticks=%lu last flush=%lu ms\r\n",
                   hh, mm, ss,
                   (unsigned long)clock_ticks(),
                   (unsigned long)clock_last_flush_ms());
    }
#if EPD_CONSOLE_DIAG
    usb_printf("IF: dc_inv=%u rst_inv=%u spi_mode=%u cs_burst=%u wire3=%u\r\n",
               (unsigned)bsp_epd_port_dc_invert(),
               (unsigned)bsp_epd_port_rst_invert(),
               (unsigned)bsp_epd_port_spi_mode(),
               (unsigned)bsp_epd_port_cs_burst(),
               (unsigned)bsp_epd_port_wire3());
    usb_printf("DATA: inv=%u\r\n", (unsigned)epd_data_invert());
#endif
}

/**
 * @brief 把 display_flush*() 的返回值统一打印成一行应答。
 *
 * "no change, refresh skipped" 表示 framebuffer 没变、没有付波形代价；
 * "refreshed in N ms" 的 N 量级也能帮助判断刷新是否真的发生
 * （全刷约 6200 ms，异常时只有几百毫秒）。
 */
static void print_refresh_result(display_status_t status, uint32_t elapsed_ms)
{
    if (status == DISPLAY_OK) {
        usb_printf("OK: refreshed in %lu ms\r\n", (unsigned long)elapsed_ms);
    } else if (status == DISPLAY_UNCHANGED) {
        usb_printf("OK: no change, refresh skipped\r\n");
    } else {
        usb_printf("ERR: %s\r\n", display_status_str(status));
    }
}

/**
 * @brief text 命令：在 framebuffer 上写 UTF-8 文字（不刷新）。
 */
static void cmd_text(char *args)
{
    int x;
    int y;
    int scale;
    char text[96];

    if (sscanf(args, "%d %d %d %95[^\r\n]", &x, &y, &scale, text) != 4) {
        usb_printf("ERR: usage text <x> <y> <size> <string>\r\n");
        return;
    }

    display_status_t status = display_text((int16_t)x, (int16_t)y, (uint8_t)scale, text);

    if (status != DISPLAY_OK) {
        usb_printf("ERR: %s (size must be 1..8)\r\n", display_status_str(status));
        return;
    }
    usb_printf("OK: text queued, send 'flush'\r\n");
}

/**
 * @brief rect 命令：画矩形（可选实心，不刷新）。
 */
static void cmd_rect(char *args)
{
    int x;
    int y;
    int w;
    int h;
    int fill = 0;
    display_status_t status;

    if (sscanf(args, "%d %d %d %d %d", &x, &y, &w, &h, &fill) < 4) {
        usb_printf("ERR: usage rect <x> <y> <w> <h> [fill]\r\n");
        return;
    }

    status = display_rect((int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h,
                          (uint8_t)(fill != 0));
    if (status != DISPLAY_OK) {
        usb_printf("ERR: %s\r\n", display_status_str(status));
        return;
    }
    usb_printf("OK: rect queued, send 'flush'\r\n");
}

/**
 * @brief 解析十六进制字节串（可连续，也可用空格分隔）。
 *
 * @param text 输入文本，如 "FF00AA" 或 "FF 00 AA"
 * @param out  输出缓冲
 * @param max  最多解析的字节数
 * @return 字节数；格式错误返回 -1
 */
static int parse_hex_bytes(const char *text, uint8_t *out, uint32_t max)
{
    uint32_t count = 0U;
    uint8_t high = 0U;
    uint8_t have_high = 0U;

    while (*text != '\0') {
        char c = *text++;
        int value;

        if (c == ' ' || c == '\t') {
            continue;
        }
        if (c >= '0' && c <= '9') {
            value = c - '0';
        } else if (c >= 'a' && c <= 'f') {
            value = c - 'a' + 10;
        } else if (c >= 'A' && c <= 'F') {
            value = c - 'A' + 10;
        } else {
            return -1;
        }

        if (have_high == 0U) {
            high = (uint8_t)value;
            have_high = 1U;
        } else {
            if (count >= max) {
                return -1;
            }
            out[count++] = (uint8_t)((high << 4) | (uint8_t)value);
            have_high = 0U;
        }
    }

    return (have_high != 0U) ? -1 : (int)count;
}

/**
 * @brief img 命令：声明一幅 1bpp 图像的几何参数，进入接收状态。
 *
 * 应答 READY 里给出总字节数与每行 stride，上位机据此分批发送 data。
 */
static void cmd_img(char *args)
{
    int x;
    int y;
    int w;
    int h;
    int fg = 0;
    int bg = 1;
    int clear = 0;
    display_status_t status;

    if (sscanf(args, "%d %d %d %d %d %d %d", &x, &y, &w, &h, &fg, &bg, &clear) < 4) {
        usb_printf("ERR: usage img <x> <y> <w> <h> [fg] [bg] [clear]\r\n");
        return;
    }

    if (clear != 0) {
        /* 先清成图像背景色，避免上一页（时钟、demo）的残留透出来。
         * 只改 framebuffer，不刷新；波形代价仍由 end 付一次。 */
        (void)display_clear((bg != 0) ? EPD_COLOR_WHITE : EPD_COLOR_BLACK);
    }

    status = display_image_begin((int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h,
                                 (uint8_t)(fg != 0), (uint8_t)(bg != 0));
    if (status != DISPLAY_OK) {
        usb_printf("ERR: %s\r\n", display_status_str(status));
        return;
    }

    s_up_x = (int16_t)x;
    s_up_y = (int16_t)y;
    s_up_w = (int16_t)w;
    s_up_h = (int16_t)h;

    usb_printf("READY %lu bytes, stride %lu, %d x %d at %d,%d\r\n",
               (unsigned long)display_image_total(),
               (unsigned long)(((uint32_t)w + 7U) / 8U),
               w, h, x, y);
}

/**
 * @brief data 命令：追加一段十六进制图像载荷。
 *
 * 每行最多 64 字节；上位机按 ACK 窗口批量发送以掩盖 COM 往返延迟。
 */
static void cmd_data(char *args)
{
    uint8_t bytes[64];
    int count;
    display_status_t status;

    if (!display_image_active()) {
        usb_printf("ERR: no active transfer, send 'img' first\r\n");
        return;
    }

    count = parse_hex_bytes(args, bytes, sizeof(bytes));
    if (count < 0) {
        usb_printf("ERR: data expects up to %lu hex bytes\r\n",
                   (unsigned long)sizeof(bytes));
        return;
    }

    status = display_image_data(bytes, (uint32_t)count);
    if (status != DISPLAY_OK) {
        usb_printf("ERR: %s (%lu/%lu)\r\n", display_status_str(status),
                   (unsigned long)display_image_received(),
                   (unsigned long)display_image_total());
        return;
    }

    usb_printf("OK %lu/%lu\r\n",
               (unsigned long)display_image_received(),
               (unsigned long)display_image_total());
}

/**
 * @brief end 命令：校验载荷完整性，刷屏并回 CRC-32 供主机比对。
 */
static void cmd_end(void)
{
    display_status_t status = display_image_end();
    uint32_t elapsed_ms = 0U;

    if (status != DISPLAY_OK) {
        usb_printf("ERR: %s (%lu/%lu)\r\n", display_status_str(status),
                   (unsigned long)display_image_received(),
                   (unsigned long)display_image_total());
        return;
    }

    status = display_flush(&elapsed_ms);
    if (status == DISPLAY_OK) {
        usb_printf("OK: image %d x %d at %d,%d, crc=%08lX, refreshed in %lu ms\r\n",
                   s_up_w, s_up_h, s_up_x, s_up_y,
                   (unsigned long)display_image_crc(), (unsigned long)elapsed_ms);
    } else {
        usb_printf("OK: image accepted, crc=%08lX; %s\r\n",
                   (unsigned long)display_image_crc(), display_status_str(status));
    }
}

/**
 * @brief 整屏刷新；framebuffer 无变化时固件会直接跳过。
 */
static void cmd_flush(void)
{
    uint32_t elapsed_ms = 0U;
    display_status_t status = display_flush(&elapsed_ms);

    print_refresh_result(status, elapsed_ms);
}

#if EPD_CONSOLE_DIAG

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

static void draw_split(void)
{
    int16_t w = (int16_t)epd_gfx_width();
    int16_t h = (int16_t)epd_gfx_height();

    epd_gfx_clear(EPD_COLOR_WHITE);
    epd_gfx_fill_rect(0, 0, (int16_t)(w / 2), h, EPD_COLOR_BLACK);
}

static void cmd_flash(void)
{
    for (uint32_t i = 0U; i < 3U; i++) {
        usb_printf("FLASH black %lu\r\n", (unsigned long)(i + 1U));
        epd_gfx_clear(EPD_COLOR_BLACK);
        epd_gfx_flush();
        bsp_delay_ms(300U);

        usb_printf("FLASH white %lu\r\n", (unsigned long)(i + 1U));
        epd_gfx_clear(EPD_COLOR_WHITE);
        epd_gfx_flush();
        bsp_delay_ms(300U);
    }
    usb_printf("FLASH done\r\n");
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

    epd_gfx_invalidate();

    usb_printf("PROBE %s: samples=%lu low=%lu high=%lu trans=%lu final=%u\r\n",
               value != 0U ? "white" : "black",
               (unsigned long)samples, (unsigned long)low, (unsigned long)high,
               (unsigned long)transitions, (unsigned)bsp_epd_port_busy());

    for (uint32_t i = 0U; i < transitions && i < 8U; i++) {
        usb_printf("  %lu ms -> %u\r\n", (unsigned long)times[i], (unsigned)levels[i]);
    }
}

static void cmd_set_profile(epd_panel_t panel)
{
    epd_set_panel(panel);
    usb_printf("init %s...\r\n", panel_name());
    epd_init(EPD_REFRESH_FULL);
    epd_gfx_invalidate();
    usb_printf("OK: %s init, BUSY=%u\r\n", panel_name(), (unsigned)bsp_epd_port_busy());
}

#endif /* EPD_CONSOLE_DIAG */

/**
 * @brief 串口接收一行的总入口（由 usbd_cdc_if.c 在收满一行后调用）。
 *
 * 负责切分命令与参数、在绘图命令前停表，然后分发到具体处理函数。
 * 本函数在 USB 接收回调的上下文里同步执行；刷屏命令会在这里阻塞 6 s。
 *
 * @param line 不含 CR/LF 的命令行
 * @param len  字节数
 */
void CDC_Receive_Line(const char *line, uint32_t len)
{
    char buffer[192];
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

    /* 任何绘图/刷新命令都接管屏幕：先停表，避免时钟的分钟刷新覆盖新内容。 */
    if (clock_running() &&
        (strcmp(cmd, "demo") == 0 || strcmp(cmd, "clear") == 0 ||
         strcmp(cmd, "text") == 0 || strcmp(cmd, "rect") == 0 ||
         strcmp(cmd, "img") == 0 || strcmp(cmd, "data") == 0 ||
         strcmp(cmd, "end") == 0 || strcmp(cmd, "flush") == 0 ||
         strcmp(cmd, "pbase") == 0 || strcmp(cmd, "pflush") == 0)) {
        clock_stop();
    }

    if (strcmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
        cmd_help();
    } else if (strcmp(cmd, "clock") == 0) {
        if (strcmp(args, "stop") == 0) {
            clock_stop();
            usb_printf("OK: clock stopped\r\n");
        } else {
            int hh = 0;
            int mm = 0;
            int ss = 0;
            int fields = (*args != '\0') ? sscanf(args, "%d:%d:%d", &hh, &mm, &ss) : 0;

            if (*args != '\0' && fields != 2 && fields != 3) {
                usb_printf("ERR: usage clock [HH:MM] | clock stop\r\n");
            } else {
                usb_printf("building clock page...\r\n");
                clock_start(hh, mm, ss);
                usb_printf("OK: clock running, 1 Hz partial refresh (full refresh every 10 min)\r\n");
            }
        }
    } else if (strcmp(cmd, "status") == 0) {
        cmd_status();
    } else if (strcmp(cmd, "dump") == 0) {
        /* Framebuffer dump for offline inspection: 32 bytes per line. */
        const uint8_t *fb = epd_gfx_framebuffer();

        for (uint32_t off = 0U; off < EPD_BUFFER_SIZE; off += 32U) {
            usb_printf("%04lX ", (unsigned long)off);
            for (uint32_t i = 0U; i < 32U && (off + i) < EPD_BUFFER_SIZE; i++) {
                usb_printf("%02X", fb[off + i]);
            }
            usb_printf("\r\n");
        }
    } else if (strcmp(cmd, "demo") == 0) {
        app_draw_demo();
        cmd_flush();
    } else if (strcmp(cmd, "clear") == 0) {
        uint8_t color = EPD_COLOR_WHITE;
        uint32_t elapsed_ms = 0U;
        display_status_t status;

        if (*args == 'b' || *args == 'B' || *args == '0') {
            color = EPD_COLOR_BLACK;
        }
        (void)display_clear(color);
        status = display_flush(&elapsed_ms);
        if (status == DISPLAY_OK) {
            usb_printf("OK: cleared %s in %lu ms\r\n",
                       color == EPD_COLOR_BLACK ? "black" : "white",
                       (unsigned long)elapsed_ms);
        } else {
            usb_printf("ERR: %s\r\n", display_status_str(status));
        }
    } else if (strcmp(cmd, "text") == 0) {
        cmd_text(args);
    } else if (strcmp(cmd, "rect") == 0) {
        cmd_rect(args);
    } else if (strcmp(cmd, "img") == 0) {
        cmd_img(args);
    } else if (strcmp(cmd, "data") == 0) {
        cmd_data(args);
    } else if (strcmp(cmd, "end") == 0) {
        cmd_end();
    } else if (strcmp(cmd, "abort") == 0) {
        display_image_abort();
        usb_printf("OK: upload aborted\r\n");
    } else if (strcmp(cmd, "flush") == 0) {
        cmd_flush();
    } else if (strcmp(cmd, "pbase") == 0) {
        uint32_t elapsed_ms = 0U;

        (void)display_baseline(&elapsed_ms);
        usb_printf("OK: baseline written, refreshed in %lu ms\r\n",
                   (unsigned long)elapsed_ms);
    } else if (strcmp(cmd, "pflush") == 0) {
        uint32_t elapsed_ms = 0U;
        display_status_t status = display_flush_partial(&elapsed_ms);

        print_refresh_result(status, elapsed_ms);
    } else if (strcmp(cmd, "inv") == 0) {
        uint8_t enable = (*args == '0') ? 0U : 1U;

        epd_set_data_invert(enable);
        usb_printf("OK: inv=%u (image bytes %s)\r\n", (unsigned)enable,
                   enable != 0U ? "complemented" : "raw");
    } else if (strcmp(cmd, "rot") == 0) {
        int rotation = atoi(args);
        if (rotation == 0 || rotation == 90 || rotation == 180 || rotation == 270) {
            epd_gfx_set_rotation((epd_rotation_t)rotation);
            usb_printf("OK: rot=%d, %u x %u\r\n", rotation,
                       (unsigned)epd_gfx_width(), (unsigned)epd_gfx_height());
        } else {
            usb_printf("ERR: rotation must be 0, 90, 180 or 270\r\n");
        }
    } else if (strcmp(cmd, "led") == 0) {
        bsp_led_set((uint8_t)(atoi(args) != 0));
        usb_printf("OK: LED=%u\r\n", (unsigned)bsp_led_get());
    } else if (strcmp(cmd, "reboot") == 0) {
        usb_printf("rebooting...\r\n");
        bsp_delay_ms(20U);
        NVIC_SystemReset();
    }
#if EPD_CONSOLE_DIAG
    else if (strcmp(cmd, "busy") == 0) {
        usb_printf("BUSY=%u\r\n", (unsigned)bsp_epd_port_busy());
    } else if (strcmp(cmd, "flash") == 0) {
        cmd_flash();
    } else if (strcmp(cmd, "checker") == 0) {
        draw_checker();
        epd_gfx_flush();
        usb_printf("OK: checker refreshed\r\n");
    } else if (strcmp(cmd, "split") == 0) {
        uint32_t start;

        draw_split();
        start = bsp_millis();
        epd_gfx_flush();
        usb_printf("OK: split refreshed in %lu ms\r\n", (unsigned long)(bsp_millis() - start));
    } else if (strcmp(cmd, "probe") == 0) {
        cmd_probe(args);
    } else if (strcmp(cmd, "csburst") == 0) {
        uint8_t enable = (*args == '0') ? 0U : 1U;
        bsp_epd_port_set_cs_burst(enable);
        usb_printf("OK: CS %s\r\n", enable ? "held for burst" : "pulsed per byte");
    } else if (strcmp(cmd, "vcom") == 0) {
        cmd_vcom(args);
    } else if (strcmp(cmd, "wr") == 0) {
        cmd_wr(args);
    } else if (strcmp(cmd, "init") == 0) {
        usb_printf("init full...\r\n");
        epd_init(EPD_REFRESH_FULL);
        epd_gfx_invalidate();
        usb_printf("OK: full init, BUSY=%u\r\n", (unsigned)bsp_epd_port_busy());
    } else if (strcmp(cmd, "part") == 0) {
        usb_printf("init partial...\r\n");
        epd_init(EPD_REFRESH_PARTIAL);
        epd_gfx_invalidate();
        usb_printf("OK: partial init, BUSY=%u\r\n", (unsigned)bsp_epd_port_busy());
    } else if (strcmp(cmd, "b73") == 0) {
        cmd_set_profile(EPD_PANEL_B73);
    } else if (strcmp(cmd, "hs") == 0) {
        cmd_set_profile(EPD_PANEL_HS);
    } else if (strcmp(cmd, "hc") == 0) {
        cmd_set_profile(EPD_PANEL_HC);
    } else if (cmd[0] == 'v' && cmd[2] == '\0' && cmd[1] >= '1' && cmd[1] <= '4') {
        switch (cmd[1]) {
        case '1':
            cmd_set_profile(EPD_PANEL_V1);
            break;
        case '2':
            cmd_set_profile(EPD_PANEL_V2);
            break;
        case '3':
            cmd_set_profile(EPD_PANEL_V3);
            break;
        default:
            cmd_set_profile(EPD_PANEL_V4);
            break;
        }
    } else if (strcmp(cmd, "sleep") == 0) {
        epd_sleep();
        usb_printf("OK: panel asleep\r\n");
    }
#endif
    else {
        usb_printf("ERR: unknown command '%s', type 'help'\r\n", cmd);
    }

    usb_printf("EPD> ");
}