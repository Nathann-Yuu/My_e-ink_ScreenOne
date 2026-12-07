#include "main.h"

#include "app.h"
#include "bsp_led.h"
#include "bsp_system.h"
#include "usb_console.h"

int main(void)
{
    bsp_led_init();
    bsp_system_init();

    usb_console_init();

    app_init();
    app_run();

    while (1) {
        usb_console_poll();
        bsp_led_tick();
        app_poll();
    }
}

void Error_Handler(void)
{
    __disable_irq();

    while (1) {
        bsp_led_toggle();
        for (volatile uint32_t i = 0U; i < 400000U; i++) {
        }
    }
}