#include <clock.h>
#include <defs.h>
#include <sbi.h>
#include <stdio.h>
#include <riscv.h>

volatile size_t ticks;

static inline uint64_t get_cycles(void)
{
#if __riscv_xlen == 64
    uint64_t n;
    __asm__ __volatile__("rdtime %0" : "=r"(n));
    return n;
#else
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
    // scounteren.TM lets U-mode sample the same read-only time counter as
    // the scheduler. This distinguishes wall time from delivered ticks
    // when an interrupt is delayed. OpenSBI enables mcounteren.TM above us.
    set_csr(scounteren, 1U << 1);
    set_csr(sie, MIP_STIP);
    clock_set_next_event();
    cprintf("++ setup timer interrupts\n");
}

void clock_set_next_event(void)
{
    // SBI takes an absolute deadline, not a periodic interval. Rearming
    // from "now" charges one tick per IRQ, even after a long debugger stop.
    sbi_set_timer(get_cycles() + TICK_CYCLES);
}
