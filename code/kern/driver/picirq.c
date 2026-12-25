#include <picirq.h>

// 保留按编号启用中断源的入口，本实验的定时器中断由 clock.c 单独开启。
void pic_enable(unsigned int irq) {}

// 旧平台会在这里初始化 8259A 中断控制器。当前 RISC-V 平台无需操作这种芯片。
void pic_init(void) {}
