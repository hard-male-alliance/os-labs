#include <clock.h>
#include <defs.h>
#include <sbi.h>
#include <stdio.h>
#include <riscv.h>

// 这是已经处理的时钟节拍数。中断处理函数会修改它，volatile 让每次读取都取得内存中的值。
volatile size_t ticks;

// rdtime 读取硬件计时器。这里的计数频率固定，不等同于处理器每秒执行多少条指令。
static inline uint64_t get_cycles(void)
{
#if __riscv_xlen == 64
    uint64_t n;
    __asm__ __volatile__("rdtime %0" : "=r"(n));
    return n;
#else
    // 32 位机器分开读取高、低两半。先后读取两次高半部，若不同，说明中间低半部溢出，
    // 跳回数字标签 1 重新读，避免把不同时刻的两半拼在一起。
    uint32_t lo, hi, tmp;
    __asm__ __volatile__(
        "1:\n"
        "rdtimeh %0\n"
        "rdtime %1\n"
        "rdtimeh %2\n"
        "bne %0, %2, 1b"
        : "=&r"(hi), "=&r"(lo), "=&r"(tmp));
    return ((uint64_t)hi << 32) | lo;
#endif
}

void clock_init(void)
{
    ticks = 0;
    // 固件已开放机器级计时权限。再设置 scounteren 的 TM 位，用户程序就能读取同一个只读计时器。
    // 中断可能延后，直接读到的经过时间与已处理的节拍数乘每拍时长可能有差别。
    set_csr(scounteren, 1U << 1);
    // 允许内核接收定时器中断，再预约第一次触发。全局中断开关由 kern_init 稍后打开。
    set_csr(sie, MIP_STIP);
    clock_set_next_event();
    cprintf("++ setup timer interrupts\n");
}

void clock_set_next_event(void)
{
    // 固件接口 SBI 要求给出下一次触发的绝对计数值，所以要加上当前读数。
    // 从现在重新计时，即使调试时暂停很久，处理一次中断也只计一个节拍。
    sbi_set_timer(get_cycles() + TICK_CYCLES);
}
