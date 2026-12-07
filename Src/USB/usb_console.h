#ifndef USB_CONSOLE_H
#define USB_CONSOLE_H

#include <stdint.h>

/* Diagnostic console commands (panel profiles, raw register access, refresh
 * tracing) are compiled out by default.  Build with -DEPD_CONSOLE_DIAG=1, or
 * set it to 1 here, to enable them for bring-up work. */
#ifndef EPD_CONSOLE_DIAG
#define EPD_CONSOLE_DIAG 0
#endif

void usb_console_init(void);
void usb_console_poll(void);
int usb_printf(const char *fmt, ...);

/* Called by the CDC interface for every complete received line. */
void CDC_Receive_Line(const char *line, uint32_t len);

#endif /* USB_CONSOLE_H */