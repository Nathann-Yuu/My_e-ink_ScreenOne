#ifndef USB_CONSOLE_H
#define USB_CONSOLE_H

#include <stdint.h>

void usb_console_init(void);
void usb_console_poll(void);
int usb_printf(const char *fmt, ...);

/* Called by the CDC interface for every complete received line. */
void CDC_Receive_Line(const char *line, uint32_t len);

#endif /* USB_CONSOLE_H */