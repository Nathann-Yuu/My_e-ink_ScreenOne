/**
 * @file  epd_config.h
 * @brief 面板几何、缓冲区大小、极性和 BUSY 超时。
 *
 * 面板：汉朔 2.13" 价签 HINK-E0213A04，250x122，单色；控制器按
 * SSD1680 兼容方式驱动。framebuffer 按行对齐到 128 像素（16 字节/行），
 * 实际只用前 122 像素。
 */
#ifndef EPD_CONFIG_H
#define EPD_CONFIG_H

/* 面板物理尺寸（竖屏原生方向）。 */
#define EPD_PANEL_WIDTH 122U
#define EPD_PANEL_HEIGHT 250U
#define EPD_BUFFER_WIDTH ((EPD_PANEL_WIDTH + 7U) / 8U)
#define EPD_BUFFER_SIZE (EPD_BUFFER_WIDTH * EPD_PANEL_HEIGHT)

/* 面板极性：1 = 发送前把每个图像字节取反。
 *
 * 这是“屏此刻的连接状态”的属性，不是控制器型号的常量：
 * - 首次上电（2026-12-07 上午）需要 1；
 * - 第一次重新插拔 FPC 后同一份固件显示反色，改为 0 正常；
 * - 第二次重新插拔后（当前状态）又需要 1，已设为编译默认值，
 *   保证开机 demo 不会先反色。
 * 用纯色场确认（'clear w' 必须全白、'clear b' 必须全黑），
 * 运行时用串口 'inv 0|1' 切换，'status' 显示实时值。
 * 每次重新插拔后都要复核，必要时修改此默认值。 */
#define EPD_DATA_INVERT_DEFAULT 1U

/* BUSY 高电平最长持续时间：HS 全刷约 6.2 s，HC 约 7.8 s。
 * 超时设 15 s 保证波形结束；提前返回会让下一次写 RAM 落在波形中间，
 * 把画面打花。 */
#define EPD_BUSY_TIMEOUT_MS 15000U

#endif /* EPD_CONFIG_H */