#include <unistd.h>
#include <proc.h>
#include <syscall.h>
#include <stdio.h>
#include <pmm.h>
#include <error.h>
#include <clock.h>
#include <sched.h>

//lab5 function1 2413077 2410824 2413174
static int sys_exit(uint64_t arg[])
{
    return do_exit((int)arg[0]);
}

static int sys_fork(uint64_t arg[])
{
    return do_fork(0, current->tf->gpr.sp, current->tf);
}

static int sys_fork_job(uint64_t arg[])
{
    return do_fork_job(0, current->tf->gpr.sp, current->tf,
                       (uint32_t)arg[0], (uint32_t)arg[1]);
}

static int sys_wait(uint64_t arg[])
{
    return do_wait((int)arg[0], (int *)(uintptr_t)arg[1]);
}

static int sys_exec(uint64_t arg[])
{
    return do_execve((const char *)(uintptr_t)arg[0], arg[1],
                     (unsigned char *)(uintptr_t)arg[2], arg[3]);
}

static int sys_yield(uint64_t arg[])
{
    return do_yield();
}

static int sys_kill(uint64_t arg[])
{
    return do_kill((int)arg[0]);
}

static int sys_getpid(uint64_t arg[])
{
    return current->pid;
}

static int sys_putc(uint64_t arg[])
{
    cputchar((int)arg[0]);
    return 0;
}

static int sys_pgdir(uint64_t arg[])
{
    print_pgdir();
    return 0;
}

static int sys_gettime(uint64_t arg[])
{
    // Multiply in the unsigned tick type; the user ABI exposes the low
    // 32 bits of milliseconds, including across a counter wrap.
    return (int)(ticks * TICK_MSEC);
}

static int sys_getcpu(uint64_t arg[])
{
    // Waiting for the CPU advances gettime, but not getcpu. Convert the
    // whole accumulated interval once to retain sub-ms service across slices.
    return (int)(sched_runtime() / TIME_COUNTS_PER_MSEC);
}

static int sys_lab6_set_priority(uint64_t arg[])
{
    lab6_set_priority((uint32_t)arg[0]);
    return 0;
}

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
    struct trapframe *tf = current->tf;
    uint64_t num = tf->gpr.a0;
    // SYS_lab6_set_priority is 255. Most smaller indices are holes,
    // so both the array bound and the function pointer matter.
    int ret = -E_INVAL;
    if (num < sizeof(syscalls) / sizeof(syscalls[0]) && syscalls[num] != NULL)
    {
        uint64_t args[] = {tf->gpr.a1, tf->gpr.a2, tf->gpr.a3, tf->gpr.a4, tf->gpr.a5};
        ret = syscalls[num](args);
    }
    tf->gpr.a0 = ret;
}
