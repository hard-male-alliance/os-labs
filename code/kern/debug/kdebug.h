#ifndef __KERN_DEBUG_KDEBUG_H__
#define __KERN_DEBUG_KDEBUG_H__

#include <defs.h>
#include <trap.h>

// 启动时可打印内核地址。后两个调试接口在本实验中仅有占位实现，调用会触发 panic。
void print_kerninfo(void);
void print_stackframe(void);
void print_debuginfo(uintptr_t eip);

#endif  /* 头文件保护结束，宏名为 __KERN_DEBUG_KDEBUG_H__ */

