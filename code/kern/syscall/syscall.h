#ifndef __KERN_SYSCALL_SYSCALL_H__
#define __KERN_SYSCALL_SYSCALL_H__

// 用户程序执行 ecall 后，异常处理函数调用这里的入口，根据系统调用号选择内核服务。
void syscall(void);

#endif  /* 头文件保护结束，宏名为 __KERN_SYSCALL_SYSCALL_H__ */

