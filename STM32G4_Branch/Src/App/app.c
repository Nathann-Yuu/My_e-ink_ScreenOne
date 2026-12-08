/**
 * @file  app.c
 * @brief 应用层入口：开机初始化、开机 demo 页面与主循环钩子。
 *
 * 上电流程：app_init() 初始化面板和显示层，app_run() 画一页 demo 并整屏
 * 刷新一次（约 6.2 s），之后 app_poll() 由主循环周期调用，负责推进时钟页。
 * 绘图函数只改 framebuffer，真正刷屏由 display_flush() 统一完成。
 */
#include "app.h"

#include <stddef.h>

#include "bsp_led.h"
#include "bsp_system.h"
#include "clock.h"
#include "display.h"
#include "epd.h"
#include "epd_gfx.h"

/**
 * @brief 初始化面板控制器与显示层。
 *
 * 初始化期间点亮 LED，便于在面板还没出图时确认 MCU 已启动；结束后熄灭。
 * 面板初始化完成后数据入口、LUT 等寄存器都处于 HS 档的可用状态。
 */
void app_init(void)
{
    bsp_led_set(1U);
    epd_init(EPD_REFRESH_FULL);
    display_init();
    epd_gfx_set_rotation(EPD_ROT_90); /* 250 x 122 横向 */
    bsp_led_set(0U);
}

/**
 * @brief 在 framebuffer 里绘制开机 demo 页（不刷新）。
 *
 * 内容用于确认寻址、旋转与极性：外框、标题反白条、以及几条硬件信息。
 * 与面板实际出图对照，可以快速判断越界、镜像或反色问题。
 */
void app_draw_demo(void)
{
    epd_gfx_clear(EPD_COLOR_WHITE);

    epd_gfx_rect(0, 0, (int16_t)epd_gfx_width(), (int16_t)epd_gfx_height(), EPD_COLOR_BLACK);
    epd_gfx_fill_rect(2, 2, (int16_t)(epd_gfx_width() - 4), 22, EPD_COLOR_BLACK);
    epd_gfx_string(8, 5, "HANS HOW 2.13 E-INK", EPD_COLOR_WHITE, EPD_GFX_TRANSPARENT, 2);

    epd_gfx_string(8, 32, "Panel : 2.13 inch, 250 x 122", EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 43, "Driver: SSD1675B, SPI mode 0", EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 54, "MCU   : STM32G431CBU6", EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 65, "SCK PA5  MOSI PA7  CS PA4", EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 76, "DC  PC4  RST PA6  BUSY PA3", EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 87, "USB : CDC console at 170 MHz", EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
    epd_gfx_string(8, 100, "Cmd : help  img  text", EPD_COLOR_BLACK, EPD_GFX_TRANSPARENT, 1);
}

/**
 * @brief 画 demo 并推到面板。上电后调用一次，阻塞约 6.2 s。
 */
void app_run(void)
{
    app_draw_demo();
    (void)display_flush(NULL);
}

/**
 * @brief 主循环钩子：推进时钟页（分钟边界时触发一次整屏刷新）。
 */
void app_poll(void)
{
    clock_poll();
}