#ifndef BSP_EPD_PORT_H
#define BSP_EPD_PORT_H

#include <stdint.h>

void bsp_epd_port_init(void);
void bsp_epd_port_reset(void);
void bsp_epd_port_write_cmd(uint8_t cmd);
void bsp_epd_port_write_data(const uint8_t *data, uint32_t length);
void bsp_epd_port_txn_begin(void);
void bsp_epd_port_txn_end(void);
uint8_t bsp_epd_port_busy(void);
uint8_t bsp_epd_port_read_data(void);
void bsp_epd_port_busy_pullup(uint8_t enable);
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