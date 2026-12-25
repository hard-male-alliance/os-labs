#ifndef __KERN_DEBUG_MONITOR_H__
#define __KERN_DEBUG_MONITOR_H__

#include <trap.h>

// 监视器从控制台接收命令。tf 指向进入时的现场，没有现场可传 NULL。
void kmonitor(struct trapframe *tf);

// argc 表示参数个数，argv 保存各参数字符串的地址。实际可用的命令以 kmonitor.c 的命令表为准。
int mon_help(int argc, char **argv, struct trapframe *tf);
int mon_kerninfo(int argc, char **argv, struct trapframe *tf);
int mon_backtrace(int argc, char **argv, struct trapframe *tf);
int mon_continue(int argc, char **argv, struct trapframe *tf);
int mon_step(int argc, char **argv, struct trapframe *tf);
int mon_breakpoint(int argc, char **argv, struct trapframe *tf);
int mon_watchpoint(int argc, char **argv, struct trapframe *tf);
int mon_delete_dr(int argc, char **argv, struct trapframe *tf);
int mon_list_dr(int argc, char **argv, struct trapframe *tf);

#endif  /* 头文件保护结束，宏名为 __KERN_DEBUG_MONITOR_H__ */

