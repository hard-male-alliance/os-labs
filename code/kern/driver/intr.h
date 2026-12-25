#ifndef __KERN_DRIVER_INTR_H__
#define __KERN_DRIVER_INTR_H__

// 控制当前硬件线程的中断总开关。若还要恢复原来的开关状态，请使用 sync.h 的保存和恢复宏。
void intr_enable(void);
void intr_disable(void);

#endif  /* 头文件保护结束，宏名为 __KERN_DRIVER_INTR_H__ */

