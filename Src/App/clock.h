#ifndef CLOCK_H
#define CLOCK_H

#include <stdint.h>

/* Clock page with a seconds display.
 *
 * clock_start() establishes a partial-refresh baseline (one full update, about
 * 6 s) and then ticks in app_poll(): every second the page is redrawn and
 * pushed with a partial update, so only the changed pixels are driven.  A full
 * baseline is redone periodically to clear accumulated ghosting. */
void clock_start(int hh, int mm, int ss);
void clock_stop(void);
uint8_t clock_running(void);
void clock_poll(void);

#endif /* CLOCK_H */