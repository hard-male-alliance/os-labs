#ifndef __KERN_DRIVER_PICIRQ_H__
#define __KERN_DRIVER_PICIRQ_H__

// 中断控制器接口。irq 是中断源编号，这两个接口在当前 RISC-V 实验中均为空实现。
void pic_init(void);
void pic_enable(unsigned int irq);

#endif  /* 头文件保护结束，宏名为 __KERN_DRIVER_PICIRQ_H__ */

