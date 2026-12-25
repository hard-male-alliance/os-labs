#ifndef __LIBS_UNISTD_H__
#define __LIBS_UNISTD_H__

// 保留的旧系统调用编号。本实验的 RISC-V 用户程序实际用 ecall 进入内核。
#define T_SYSCALL 0x80

// QEMU 的 virt 平台上，rdtime 每秒增加一千万次，与处理器执行指令的快慢无关。
// fork_job 的预计用时以整拍计，gettime 把已经处理的拍数换算成毫秒。
#define TIME_COUNTS_PER_MSEC 10000U
#define TICK_MSEC 10U

// 系统调用号由用户库和内核共同使用。只有 kern/syscall/syscall.c 里已登记的编号才有对应服务。
#define SYS_exit 1
#define SYS_fork 2
#define SYS_wait 3
#define SYS_exec 4
#define SYS_clone 5
#define SYS_yield 10
#define SYS_sleep 11
#define SYS_kill 12
#define SYS_gettime 17
#define SYS_getpid 18
#define SYS_brk 19
#define SYS_mmap 20
#define SYS_munmap 21
#define SYS_shmem 22
#define SYS_putc 30
#define SYS_pgdir 31
// 实验六增加的接口分别用于修改权重、带预计用时创建子进程和读取进程实际运行时间。
#define SYS_lab6_set_priority 255
#define SYS_fork_job 256
#define SYS_getcpu 257

// 创建进程时可以组合的选项标志。
#define CLONE_VM 0x00000100      // 让父子进程共享虚拟地址空间
#define CLONE_THREAD 0x00000200  // 线程组选项，供相关接口使用

#endif  /* 头文件保护结束，宏名为 __LIBS_UNISTD_H__ */
