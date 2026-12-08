/**
 * @file  bsp_epd_port.h
 * @brief 面板硬件接口（ESP32）：SPI、CS/DC/RST 与 BUSY 引脚。
 *
 * 接线（ESP32-WROOM-32）：
 *   SCK  GPIO18   SPI2_SCK
 *   MOSI GPIO23   SPI2_MOSI
 *   CS   GPIO4    GPIO 输出
 *   DC   GPIO32   GPIO 输出
 *   RST  GPIO33   GPIO 输出
 *   BUSY GPIO25   GPIO 输入，高 = 忙，内部下拉
 *
 * 4 线 SPI、mode 0、只写；BUSY 内部下拉使未接面板时读 0，便于区分
 * “真忙”和“没接”。
 */
#ifndef BSP_EPD_PORT_H
#define BSP_EPD_PORT_H

#include <stdint.h>

/* 初始化 GPIO 与 SPI2（可重复调用，总线只初始化一次）。 */
void bsp_epd_port_init(void);
/* 复位面板：高 200 ms -> 低 2 ms -> 高 200 ms。 */
void bsp_epd_port_reset(void);
/* 发送一个命令字节（D/C = 0）。 */
void bsp_epd_port_write_cmd(uint8_t cmd);
/* 发送数据字节（D/C = 1），可分多次调用。 */
void bsp_epd_port_write_data(const uint8_t *data, uint32_t length);
/* 读 BUSY 引脚，1 = 忙。 */
uint8_t bsp_epd_port_busy(void);
/* 本屏 SDA 无回读通路，恒返回 0xFF（仅诊断）。 */
uint8_t bsp_epd_port_read_data(void);

#endif /* BSP_EPD_PORT_H */