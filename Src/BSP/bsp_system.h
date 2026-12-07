#ifndef BSP_SYSTEM_H
#define BSP_SYSTEM_H

#include <stdint.h>

void bsp_system_init(void);
void bsp_delay_ms(uint32_t ms);
void bsp_delay_us(uint32_t us);
uint32_t bsp_millis(void);
void Error_Handler(void);

#endif /* BSP_SYSTEM_H */