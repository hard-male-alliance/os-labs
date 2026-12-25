#ifndef __KERN_DRIVER_CLOCK_H__
#define __KERN_DRIVER_CLOCK_H__

#include <defs.h>
#include <unistd.h>

// 每毫秒的计数次数乘每拍的毫秒数。在本实验中，10000 乘 10 得到每拍 100000 个计时单位。
#define TICK_CYCLES (TIME_COUNTS_PER_MSEC * TICK_MSEC)

// ticks 由中断处理函数累加，包含处理器空闲时收到的节拍。
extern volatile size_t ticks;

void clock_init(void);
void clock_set_next_event(void);

#endif  /* 头文件保护结束，宏名为 __KERN_DRIVER_CLOCK_H__ */
