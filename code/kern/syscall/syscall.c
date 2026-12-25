#include <unistd.h>
#include <proc.h>
#include <syscall.h>
#include <stdio.h>
#include <pmm.h>
#include <error.h>
#include <clock.h>
#include <sched.h>

//lab5 function1 2413077 2410824 2413174  把系统调用的寄存器参数转成内核函数需要的类型
static int sys_exit(uint64_t arg[])
{
    return do_exit((int)arg[0]);
}

// 复制当前现场，让子进程从同一条用户指令继续。两个进程靠返回值区分自己是谁。
static int sys_fork(uint64_t arg[])
{
    return do_fork(0, current->tf->gpr.sp, current->tf);
}

// 扩展的创建接口还传入预计用时和权重，第一次调度就能使用它们。
static int sys_fork_job(uint64_t arg[])
{
    return do_fork_job(0, current->tf->gpr.sp, current->tf,
                       (uint32_t)arg[0], (uint32_t)arg[1]);
}

// 用户传来的是数值形式的地址。转成指针后，do_wait 还要验证它是否允许写入。
static int sys_wait(uint64_t arg[])
{
    return do_wait((int)arg[0], (int *)(uintptr_t)arg[1]);
}

// 用指定程序替换当前进程的内容。名称和二进制数据各带一个长度。
static int sys_exec(uint64_t arg[])
{
    return do_execve((const char *)(uintptr_t)arg[0], arg[1],
                     (unsigned char *)(uintptr_t)arg[2], arg[3]);
}

// 主动让出只提出调度请求，异常处理返回时才实际选择下一位。
static int sys_yield(uint64_t arg[])
{
    return do_yield();
}

// 按进程号请求终止目标，退出和回收由进程管理模块完成。
static int sys_kill(uint64_t arg[])
{
    return do_kill((int)arg[0]);
}

static int sys_getpid(uint64_t arg[])
{
    return current->pid;
}

// 输出一个字符。用户程序通过此接口使用内核控制台。
static int sys_putc(uint64_t arg[])
{
    cputchar((int)arg[0]);
    return 0;
}

// 请求内核输出页表相关信息，具体支持情况由内存管理模块决定。
static int sys_pgdir(uint64_t arg[])
{
    print_pgdir();
    return 0;
}

static int sys_gettime(uint64_t arg[])
{
    // 全局时钟即使在进程等待时也继续走。用无符号节拍数乘每拍毫秒数，
    // 按约定只向用户返回低 32 位，计数过大时会绕回。
    return (int)(ticks * TICK_MSEC);
}

static int sys_getcpu(uint64_t arg[])
{
    // 排队等待会使 gettime 增长，getcpu 只统计当前进程实际运行的时间。
    // 把各轮时间累加后只换算一次毫秒，避免每轮都丢掉不足一毫秒的部分。
    return (int)(sched_runtime() / TIME_COUNTS_PER_MSEC);
}

// 交给调度器处理权重变化，确保中途改权重时不会重复计算已经用过的时间。
static int sys_lab6_set_priority(uint64_t arg[])
{
    lab6_set_priority((uint32_t)arg[0]);
    return 0;
}

// 数组下标是系统调用号，元素是处理函数的地址。方括号指定下标，未填写的位置默认为空指针。
static int (*const syscalls[])(uint64_t arg[]) = {
    [SYS_exit] = sys_exit,
    [SYS_fork] = sys_fork,
    [SYS_wait] = sys_wait,
    [SYS_exec] = sys_exec,
    [SYS_yield] = sys_yield,
    [SYS_kill] = sys_kill,
    [SYS_getpid] = sys_getpid,
    [SYS_putc] = sys_putc,
    [SYS_pgdir] = sys_pgdir,
    [SYS_gettime] = sys_gettime,
    [SYS_lab6_set_priority] = sys_lab6_set_priority,
    [SYS_fork_job] = sys_fork_job,
    [SYS_getcpu] = sys_getcpu,
};

void syscall(void)
{
    // 本实验约定 a0 传调用号，a1 到 a5 传参数，返回时复用 a0 放结果。两端约定要与 user/libs/syscall.c 一致。
    struct trapframe *tf = current->tf;
    uint64_t num = tf->gpr.a0;
    // 设置权重的调用号是 255，中间很多号码没有实现。既要检查下标没有越界，
    // 也要检查表项确实指向函数。任一检查失败都返回参数错误。
    int ret = -E_INVAL;
    if (num < sizeof(syscalls) / sizeof(syscalls[0]) && syscalls[num] != NULL)
    {
        uint64_t args[] = {tf->gpr.a1, tf->gpr.a2, tf->gpr.a3, tf->gpr.a4, tf->gpr.a5};
        ret = syscalls[num](args);
    }
    tf->gpr.a0 = ret;
}
