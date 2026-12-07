#ifndef CLOCK_H
#define CLOCK_H

#include <stdint.h>

/* Minute-resolution clock page.
 *
 * The page is redrawn when the minute changes and pushed with a full update
 * (~6.2 s).  Seconds are not shown: this panel's factory LUT has no partial
 * phase section, so 0x22=0xFF does not drive pixels (see Doc/开发调测记录.md
 * §10.6).  clock_start() takes hh:mm:ss so the caller can seed the time. */
void clock_start(int hh, int mm, int ss);
void clock_stop(void);
uint8_t clock_running(void);
void clock_poll(void);

/* Diagnostics for the console: how many one-second updates ran, how long the
 * last one took, and the time the page currently shows. */
uint32_t clock_ticks(void);
uint32_t clock_last_flush_ms(void);
void clock_now(int *hh, int *mm, int *ss);

#endif /* CLOCK_H */