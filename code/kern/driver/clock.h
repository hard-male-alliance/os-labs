#ifndef __KERN_DRIVER_CLOCK_H__
#define __KERN_DRIVER_CLOCK_H__

#include <defs.h>
#include <unistd.h>

#define TICK_CYCLES (TIME_COUNTS_PER_MSEC * TICK_MSEC)

extern volatile size_t ticks;

void clock_init(void);
void clock_set_next_event(void);

#endif /* !__KERN_DRIVER_CLOCK_H__ */
