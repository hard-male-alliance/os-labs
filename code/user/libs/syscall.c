#include <defs.h>
#include <unistd.h>
#include <syscall.h>

// uCore uses a0 for both the call number and result; Linux uses a7 for
// the number. Bind full RV64 registers so a pointer survives the trip.
// Fixed arguments also avoid reading nonexistent varargs on zero-arg calls.
static inline int syscall(uint64_t num, uint64_t arg1, uint64_t arg2,
                          uint64_t arg3, uint64_t arg4)
{
    register uint64_t a0 asm("a0") = num;
    register uint64_t a1 asm("a1") = arg1;
    register uint64_t a2 asm("a2") = arg2;
    register uint64_t a3 asm("a3") = arg3;
    register uint64_t a4 asm("a4") = arg4;
    asm volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a2), "r"(a3), "r"(a4) : "memory");
    return (int)a0;
}

int sys_exit(int64_t error_code)
{
    return syscall(SYS_exit, error_code, 0, 0, 0);
}

int sys_fork(void)
{
    return syscall(SYS_fork, 0, 0, 0, 0);
}

int sys_fork_job(uint32_t estimate_ticks, uint32_t weight)
{
    return syscall(SYS_fork_job, estimate_ticks, weight, 0, 0);
}

int sys_wait(int64_t pid, int *store)
{
    return syscall(SYS_wait, pid, (uintptr_t)store, 0, 0);
}

int sys_exec(const char *name, size_t len, const unsigned char *binary, size_t size)
{
    return syscall(SYS_exec, (uintptr_t)name, len, (uintptr_t)binary, size);
}

int sys_yield(void)
{
    return syscall(SYS_yield, 0, 0, 0, 0);
}

int sys_kill(int64_t pid)
{
    return syscall(SYS_kill, pid, 0, 0, 0);
}

int sys_getpid(void)
{
    return syscall(SYS_getpid, 0, 0, 0, 0);
}

int sys_putc(int64_t c)
{
    return syscall(SYS_putc, c, 0, 0, 0);
}

int sys_pgdir(void)
{
    return syscall(SYS_pgdir, 0, 0, 0, 0);
}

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
