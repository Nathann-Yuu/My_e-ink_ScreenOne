/**
 * @file    usb_cmd.h
 * @brief   USB/CDC command parser for WS2812 mode control
 *
 * Command format: single-line ASCII commands via USB CDC
 *   mode <0-6>       - Set lighting mode
 *   color <R> <G> <B>- Set static/breathing color (0-255 each)
 *   speed <0-255>    - Set animation speed
 *   help             - Print help
 *   status           - Print current status
 */

#ifndef __USB_CMD_H
#define __USB_CMD_H

#include "main.h"

/* Initialize the command handler */
void usb_cmd_init(void);

/* Called from CDC interface when a complete line is received */
void CDC_Receive_Line(const char *line, uint32_t len);

#endif /* __USB_CMD_H */
