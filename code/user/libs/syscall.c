#include <defs.h>
#include <unistd.h>
#include <syscall.h>

// 用户程序不能直接操作内核的数据结构。先按约定填好寄存器，再用 ecall 进入内核。
// 本实验的 uCore 用 a0 同时传调用号和接收结果，Linux 的 RISC-V 接口则用 a7 传调用号。
// 指针用完整的 64 位寄存器传递。固定列出四个参数，不用的位置补零，避免读取不存在的可变参数。
static inline int syscall(uint64_t num, uint64_t arg1, uint64_t arg2,
                          uint64_t arg3, uint64_t arg4)
{
    register uint64_t a0 asm("a0") = num;
    register uint64_t a1 asm("a1") = arg1;
    register uint64_t a2 asm("a2") = arg2;
    register uint64_t a3 asm("a3") = arg3;
    register uint64_t a4 asm("a4") = arg4;
    // 加号表示 a0 既是输入也是输出。memory 提醒编译器内核可能改变指针指向的内存。
    asm volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a2), "r"(a3), "r"(a4) : "memory");
    return (int)a0;
}

// 下面把不同服务包装成普通 C 函数。第一个参数是服务编号，可在 libs/unistd.h 中查到。
int sys_exit(int64_t error_code)
{
    return syscall(SYS_exit, error_code, 0, 0, 0);
}

int sys_fork(void)
{
    return syscall(SYS_fork, 0, 0, 0, 0);
}

// 创建时就告诉调度器预计用时和权重，避免等子进程首次运行后才设置。
int sys_fork_job(uint32_t estimate_ticks, uint32_t weight)
{
    return syscall(SYS_fork_job, estimate_ticks, weight, 0, 0);
}

// 退出状态需要内核写回，因此传的是存放结果的地址。uintptr_t 可以容纳完整的指针值。
int sys_wait(int64_t pid, int *store)
{
    return syscall(SYS_wait, pid, (uintptr_t)store, 0, 0);
}

// 同时传递程序名和可执行文件内容，各自跟着长度，内核据此检查读取范围。
int sys_exec(const char *name, size_t len, const unsigned char *binary, size_t size)
{
    return syscall(SYS_exec, (uintptr_t)name, len, (uintptr_t)binary, size);
}

// 主动请求重新调度。内核仍有可能选中当前进程。
int sys_yield(void)
{
    return syscall(SYS_yield, 0, 0, 0, 0);
}

// 终止请求用进程号指定目标。返回成功表示请求已提交，回收仍需等待接口。
int sys_kill(int64_t pid)
{
    return syscall(SYS_kill, pid, 0, 0, 0);
}

int sys_getpid(void)
{
    return syscall(SYS_getpid, 0, 0, 0, 0);
}

// 用户进程通过系统调用输出单个字符，不能自行调用只对内核开放的固件接口。
int sys_putc(int64_t c)
{
    return syscall(SYS_putc, c, 0, 0, 0);
}

int sys_pgdir(void)
{
    return syscall(SYS_pgdir, 0, 0, 0, 0);
}

// 下面两个读数分别表示节拍换算出的全局时间和本进程实际运行时间，单位都是毫秒。
int sys_gettime(void)
{
    return syscall(SYS_gettime, 0, 0, 0, 0);
}

int sys_getcpu(void)
{
    return syscall(SYS_getcpu, 0, 0, 0, 0);
}

void sys_lab6_set_priority(uint64_t priority)
{
    syscall(SYS_lab6_set_priority, priority, 0, 0, 0);
}
