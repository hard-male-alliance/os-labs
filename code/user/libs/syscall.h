#ifndef __USER_LIBS_SYSCALL_H__
#define __USER_LIBS_SYSCALL_H__

// 用户库与内核之间的接口。实现见同目录 syscall.c，内核接收端见 kern/syscall/syscall.c。
int sys_exit(int64_t error_code);
int sys_fork(void);
int sys_fork_job(uint32_t estimate_ticks, uint32_t weight);
int sys_wait(int64_t pid, int *store);
int sys_exec(const char *name, size_t len, const unsigned char *binary, size_t size);
int sys_yield(void);
int sys_kill(int64_t pid);
int sys_getpid(void);
int sys_putc(int64_t c);
int sys_pgdir(void);
int sys_gettime(void);
int sys_getcpu(void);
// 实验六用这个接口修改当前进程的调度权重。
void sys_lab6_set_priority(uint64_t priority);

#endif  /* 头文件保护结束，宏名为 __USER_LIBS_SYSCALL_H__ */
