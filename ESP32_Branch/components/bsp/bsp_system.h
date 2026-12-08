#pragma once

#include <stdint.h>

void bsp_system_log_info(void);

void bsp_delay_ms(uint32_t ms);
void bsp_delay_us(uint32_t us);
uint32_t bsp_millis(void);