#ifndef __KERN_DRIVER_DTB_H__
#define __KERN_DRIVER_DTB_H__

#include <defs.h>

// 启动汇编 entry.S 保存的硬件线程编号和设备树二进制数据（DTB）的物理地址。
extern uint64_t boot_hartid;
extern uint64_t boot_dtb;

// 初始化后可查询物理内存的起始地址和字节数。若解析失败，两者保持初值零。
void dtb_init(void);
uint64_t get_memory_base(void);
uint64_t get_memory_size(void);

#endif  /* 头文件保护结束，宏名为 __KERN_DRIVER_DTB_H__ */


