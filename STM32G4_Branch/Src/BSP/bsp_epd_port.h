/**
 * @file  bsp_epd_port.h
 * @brief 面板硬件接口：SPI、CS/DC/RST 与 BUSY 引脚。
 *
 * 正常显示只需要 init / reset / write_cmd / write_data / busy；
 * 其余函数是早期硬件排查留下的诊断开关，默认构建不使用。
 */
#ifndef BSP_EPD_PORT_H
#define BSP_EPD_PORT_H

#include <stdint.h>

/* 初始化 GPIO 与 SPI1（4 线、mode 0、约 1.33 MHz）。 */
void bsp_epd_port_init(void);
/* 复位面板：高 200 ms -> 低 2 ms -> 高 200 ms。 */
void bsp_epd_port_reset(void);
/* 发送一个命令字节（D/C = 0）。 */
void bsp_epd_port_write_cmd(uint8_t cmd);
/* 发送数据字节（D/C = 1），可分多次调用。 */
void bsp_epd_port_write_data(const uint8_t *data, uint32_t length);
/* 显式 CS 事务边界，用于让一条命令和它的参数留在同一帧内。 */
void bsp_epd_port_txn_begin(void);
void bsp_epd_port_txn_end(void);
/* 读 BUSY 引脚，1 = 忙。 */
uint8_t bsp_epd_port_busy(void);

/* --- 以下为诊断接口 --- */
uint8_t bsp_epd_port_read_data(void);          /* 位操作回读，本屏恒为 0xFF */
void bsp_epd_port_busy_pullup(uint8_t enable); /* 切换 BUSY 上下拉 */
void bsp_epd_port_set_cs_burst(uint8_t enable);
uint8_t bsp_epd_port_cs_burst(void);
void bsp_epd_port_set_dc_invert(uint8_t enable);
uint8_t bsp_epd_port_dc_invert(void);
void bsp_epd_port_set_wire3(uint8_t enable);
uint8_t bsp_epd_port_wire3(void);
void bsp_epd_port_set_rst_invert(uint8_t enable);
uint8_t bsp_epd_port_rst_invert(void);
void bsp_epd_port_set_spi_mode(uint8_t mode);
uint8_t bsp_epd_port_spi_mode(void);
void bsp_epd_port_debug_pin(uint8_t pin, uint8_t level);

#endif /* BSP_EPD_PORT_H */