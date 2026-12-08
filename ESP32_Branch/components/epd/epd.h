/**
 * @file  epd.h
 * @brief 面板驱动接口：profile 选择、初始化、整帧/局部刷新与诊断。
 *
 * 颜色约定与图形层一致：EPD_COLOR_WHITE=1、EPD_COLOR_BLACK=0。
 * 正常使用只需 epd_init() + epd_display()；HS 档的局刷需要局部 LUT，
 * 由 epd_display_partial_pair() 处理（约 0.52 s，见 epd.c 文件头）。
 */
#ifndef EPD_H
#define EPD_H

#include <stdint.h>

#include "epd_config.h"

#define EPD_COLOR_BLACK 0U
#define EPD_COLOR_WHITE 1U

typedef enum {
    EPD_REFRESH_FULL = 0,
    EPD_REFRESH_PARTIAL = 1,
} epd_refresh_mode_t;

typedef enum {
    EPD_PANEL_V2 = 0, /* SSD1680/GDEH0213B73: 70 字节 LUT, 0xC7 */
    EPD_PANEL_V4 = 1, /* SSD1680Z8 V4: OTP 波形, 0xF7        */
    EPD_PANEL_V1 = 2, /* 2017 SSD1675: 30 字节 LUT, 0xC4      */
    EPD_PANEL_V3 = 3, /* UC8151 V3: 153 字节波形, 0xC7        */
    EPD_PANEL_B73 = 4, /* GxEPD2 GDEH0213B73: 90 字节 LUT      */
    EPD_PANEL_HS = 5,  /* HINK-E0213A04 汉朔: 30 字节 LUT, 0xC7（默认） */
    EPD_PANEL_HC = 6,  /* HanshowClock 驱动: 29 字节 LUT, 列优先 */
} epd_panel_t;

/* profile 选择（只改变量；切换后需调用 epd_init）。 */
void epd_set_panel(epd_panel_t panel);
epd_panel_t epd_panel(void);

/* 面板极性：1 = 图像字节取反。与 profile 无关，随屏/接线状态变化。 */
void epd_set_data_invert(uint8_t enable);
uint8_t epd_data_invert(void);

/* 初始化：上电后至少调用一次全刷初始化。局部模式复用全刷初始化的
 * RAM 窗口，因此顺序应为 epd_init(FULL) -> epd_init(PARTIAL)。 */
void epd_init(epd_refresh_mode_t mode);

/* 整屏填色 / 整帧刷新（均阻塞到 BUSY 变低）。 */
void epd_clear(uint8_t color);
void epd_display(const uint8_t *image);

/* 诊断：同一帧写两个 bank 后用指定 0x22 值刷新。 */
void epd_display_dual(const uint8_t *image, uint8_t update_sequence);

/* 局部刷新接口（HS 档已实现并验证；其它 profile 视 LUT 而定）。 */
void epd_display_partial(const uint8_t *image);
/* 只重写原生坐标窗口的 RAM（HS 档）；局刷波形仍扫全屏，其它 profile 退回整屏局刷。 */
void epd_display_partial_window(const uint8_t *image, uint16_t x, uint16_t y,
                                uint16_t w, uint16_t h);
void epd_display_partial_pair(const uint8_t *image, const uint8_t *previous);
void epd_display_partial_base(const uint8_t *image);

/* 深睡眠；唤醒需重新复位并初始化。 */
void epd_sleep(void);

/* 诊断：载入纯色并触发刷新但不等待，用于外部采样 BUSY。 */
void epd_probe_begin(uint8_t value);
void epd_probe_refresh(void);

/* 诊断：原始命令写/读（本屏 SDA 无回读，读恒为 0xFF）。 */
void epd_raw_write(uint8_t cmd, const uint8_t *data, uint32_t length);
void epd_raw_read(uint8_t cmd, uint8_t *buffer, uint32_t length);

/* 面板原生尺寸与 framebuffer 大小（122x250，4000 字节）。 */
uint16_t epd_width(void);
uint16_t epd_height(void);
uint32_t epd_buffer_size(void);

#endif /* EPD_H */