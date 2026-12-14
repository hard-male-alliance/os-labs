#include <defs.h>
#include <mmu.h>
#include <memlayout.h>
#include <clock.h>
#include <trap.h>
#include <riscv.h>
#include <stdio.h>
#include <assert.h>
#include <proc.h>
#include <vmm.h>
#include <pmm.h>
#include <syscall.h>
#include <error.h>
#include <sched.h>

/* RISC-V direct mode: one stvec entry; C dispatches by scause. */
void idt_init(void)
{
    extern void __alltraps(void);
    /* Set sscratch register to 0, indicating to exception vector that we are
     * presently executing in the kernel */
    write_csr(sscratch, 0);
    /* Set the exception vector address */
    write_csr(stvec, &__alltraps);
    /* Allow kernel to access user memory */
    set_csr(sstatus, SSTATUS_SUM);
}

/* trap_in_kernel - test if trap happened in kernel */
bool trap_in_kernel(struct trapframe *tf)
{
    return (tf->status & SSTATUS_SPP) != 0;
}

void print_trapframe(struct trapframe *tf)
{
    // A 32-bit hex dump would hide scause's interrupt bit and the
    // high half of kernel addresses. Each saved RV64 slot has 16 digits.
    cprintf("trapframe at %p\n", tf);
    print_regs(&tf->gpr);
    cprintf("  status   0x%016llx\n", tf->status);
    cprintf("  epc      0x%016llx\n", tf->epc);
    cprintf("  tval 0x%016llx\n", tf->tval);
    cprintf("  cause    0x%016llx\n", tf->cause);
}

void print_regs(struct pushregs *gpr)
{
    cprintf("  zero     0x%016llx\n", gpr->zero);
    cprintf("  ra       0x%016llx\n", gpr->ra);
    cprintf("  sp       0x%016llx\n", gpr->sp);
    cprintf("  gp       0x%016llx\n", gpr->gp);
    cprintf("  tp       0x%016llx\n", gpr->tp);
    cprintf("  t0       0x%016llx\n", gpr->t0);
    cprintf("  t1       0x%016llx\n", gpr->t1);
    cprintf("  t2       0x%016llx\n", gpr->t2);
    cprintf("  s0       0x%016llx\n", gpr->s0);
    cprintf("  s1       0x%016llx\n", gpr->s1);
    cprintf("  a0       0x%016llx\n", gpr->a0);
    cprintf("  a1       0x%016llx\n", gpr->a1);
    cprintf("  a2       0x%016llx\n", gpr->a2);
    cprintf("  a3       0x%016llx\n", gpr->a3);
    cprintf("  a4       0x%016llx\n", gpr->a4);
    cprintf("  a5       0x%016llx\n", gpr->a5);
    cprintf("  a6       0x%016llx\n", gpr->a6);
    cprintf("  a7       0x%016llx\n", gpr->a7);
    cprintf("  s2       0x%016llx\n", gpr->s2);
    cprintf("  s3       0x%016llx\n", gpr->s3);
    cprintf("  s4       0x%016llx\n", gpr->s4);
    cprintf("  s5       0x%016llx\n", gpr->s5);
    cprintf("  s6       0x%016llx\n", gpr->s6);
    cprintf("  s7       0x%016llx\n", gpr->s7);
    cprintf("  s8       0x%016llx\n", gpr->s8);
    cprintf("  s9       0x%016llx\n", gpr->s9);
    cprintf("  s10      0x%016llx\n", gpr->s10);
    cprintf("  s11      0x%016llx\n", gpr->s11);
    cprintf("  t3       0x%016llx\n", gpr->t3);
    cprintf("  t4       0x%016llx\n", gpr->t4);
    cprintf("  t5       0x%016llx\n", gpr->t5);
    cprintf("  t6       0x%016llx\n", gpr->t6);
}

//lab3 function1 2413077 2410824 2413174
//lab6 function1-2 2413077 2410824 2413174 update interrupt_handler
void interrupt_handler(struct trapframe *tf)
{
    // The top bit in scause distinguishes interrupts from exceptions.
    // Strip that bit only; the low bits still identify the interrupt source.
    uintptr_t irq = tf->cause & ~((uintptr_t)1 << (sizeof(uintptr_t) * 8 - 1));
    if (irq == IRQ_S_TIMER)
    {
        /*
         * Rearm the one-shot timer first. ticks drives user-visible time
         * even if idle is running. Only the policy knows how much service
         * earns another scheduling decision: setting need_resched here on
         * every IRQ would silently turn a five-tick quantum into one tick.
         */
        clock_set_next_event();
        ticks++;
        if (current != NULL)
            sched_class_proc_tick(current);
        return;
    }
    print_trapframe(tf);
    panic("unexpected interrupt");
}

//lab5 function1 2413077 2410824 2413174
void exception_handler(struct trapframe *tf)
{
    if (tf->cause == CAUSE_USER_ECALL)
    {
        // ecall is a 32-bit instruction. Advance once, before fork copies
        // this frame. A repaired COW fault instead retries the same store.
        tf->epc += 4;
        syscall();
        return;
    }
    if (!trap_in_kernel(tf))
    {
        int ret = -E_FAULT;
        if (tf->cause == CAUSE_STORE_PAGE_FAULT)
            ret = resolve_cow(current->mm->pgdir, tf->tval);
        if (ret == 0)
            return;
        cprintf("user fault: pid=%d, cause=%llu, epc=%p, address=%p\n",
                current->pid, tf->cause, (void *)tf->epc, (void *)tf->tval);
        do_exit(ret);
    }
    print_trapframe(tf);
    panic("unexpected supervisor exception");
}

static inline void trap_dispatch(struct trapframe *tf)
{
    if ((intptr_t)tf->cause < 0)
    {
        // interrupts
        interrupt_handler(tf);
    }
    else
    {
        // exceptions
        exception_handler(tf);
    }
}

void trap(struct trapframe *tf)
{
    if (current == NULL)
    {
        trap_dispatch(tf);
        return;
    }

    // A nested S-mode trap must restore the outer syscall's frame. Keep
    // the interrupted privilege level even if exec rewrites the frame.
    bool in_kernel = trap_in_kernel(tf);
    struct trapframe *previous = current->tf;
    current->tf = tf;
    trap_dispatch(tf);
    current->tf = previous;

    // Kernel code is cooperative: it may hold a partially updated list.
    // Defer preemption to a user return (idle polls the flag separately).
    if (in_kernel)
        return;
    if (current->need_resched)
        schedule();
    // Another task can kill us while schedule() is suspended on our stack.
    if (current->flags & PF_EXITING)
        do_exit(-E_KILLED);
}
