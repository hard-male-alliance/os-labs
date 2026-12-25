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

// 陷阱是处理器因中断或异常转入内核的过程。RISC-V 的直接模式只设置一个入口 stvec，
// 由汇编保存现场后交给 C 代码，根据 scause 寄存器里的原因编号分发。
void idt_init(void)
{
    extern void __alltraps(void);
    // 内核中把 sscratch 置零。入口汇编看见零就知道这次是在内核里被打断的，沿用当前栈。
    write_csr(sscratch, 0);
    // 把统一入口的地址写入 stvec，以后发生陷阱就从那里开始执行。
    write_csr(stvec, &__alltraps);
    // 允许内核按页表权限读写用户页，便于系统调用复制数据。
    set_csr(sstatus, SSTATUS_SUM);
}

// 读保存的 SPP 位判断被打断时的权限。1 表示内核态，0 表示用户态。
bool trap_in_kernel(struct trapframe *tf)
{
    return (tf->status & SSTATUS_SPP) != 0;
}

void print_trapframe(struct trapframe *tf)
{
    // RV64 每个寄存器有 64 位，需要 16 个十六进制数字。若只打印 32 位，
    // 就会看不到 scause 的中断标志和内核地址的高半部分。
    cprintf("trapframe at %p\n", tf);
    print_regs(&tf->gpr);
    cprintf("  status   0x%016llx\n", tf->status);
    cprintf("  epc      0x%016llx\n", tf->epc);
    cprintf("  tval 0x%016llx\n", tf->tval);
    cprintf("  cause    0x%016llx\n", tf->cause);
}

// 按寄存器名称打印陷阱帧中的值，可配合 trap.h 和汇编逐项核对。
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
    // 若要追踪一次系统调用，可对照 user/libs/syscall.c 看 a0 中的调用号和随后几个参数。
    // 系统调用结束后，内核会把 a0 的值改成返回结果。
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

//lab3 function1 2413077 2410824 2413174  处理外部事件产生的中断
//lab6 function1-2 2413077 2410824 2413174 更新 interrupt_handler 的时钟分支
void interrupt_handler(struct trapframe *tf)
{
    // scause 最高位标明这是中断。先把 1 移到最高位再按位取反，
    // 与原值按位相与就只清掉最高位，余下的编号告诉我们中断来源。
    uintptr_t irq = tf->cause & ~((uintptr_t)1 << (sizeof(uintptr_t) * 8 - 1));
    if (irq == IRQ_S_TIMER)
    {
        // 定时器设置一次只触发一次，先预约下一次中断。全局 ticks 为用户计时，空闲时也要走。
        // 是否换进程由调度策略决定。假如每次时钟中断都直接请求换人，
        // 原来可以连续运行 5 拍的进程就会每隔 1 拍被迫重新排队。
        clock_set_next_event();
        ticks++;
        if (current != NULL)
            sched_class_proc_tick(current);
        return;
    }
    print_trapframe(tf);
    panic("unexpected interrupt");
}

//lab5 function1 2413077 2410824 2413174  处理执行当前指令引发的异常
void exception_handler(struct trapframe *tf)
{
    if (tf->cause == CAUSE_USER_ECALL)
    {
        // 用户用 ecall 请求内核服务。这条指令长 4 字节，先把返回位置移到下一条，再让 fork 复制现场，
        // 否则父子进程返回后会反复调用。下面的写时复制故障修好后要重试原写指令，不能跳过它。
        tf->epc += 4;
        syscall();
        return;
    }
    if (!trap_in_kernel(tf))
    {
        int ret = -E_FAULT;
        // 用户写入共享只读页时，尝试写时复制（COW），为需要单独修改的进程准备可写页面。
        // 若无法修复，就结束出错的用户进程。内核自身的意外异常则打印现场并停机。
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
    // 把原因值看作有符号整数，最高位为 1 就表现为负数。
    if ((intptr_t)tf->cause < 0)
    {
        // 中断由时钟等事件引起，不依赖当前执行哪条指令。
        interrupt_handler(tf);
    }
    else
    {
        // 异常由具体指令触发，包括有意执行的系统调用。
        exception_handler(tf);
    }
}

void trap(struct trapframe *tf)
{
    // 启动早期还没有当前进程，直接处理即可，不能访问 current 的字段。
    if (current == NULL)
    {
        trap_dispatch(tf);
        return;
    }

    // 内核处理系统调用时也可能再次发生陷阱。先保存外层陷阱帧，内层处理完再恢复。
    // 还要提前记住被打断时的权限，因为 exec 加载新程序会重写现场。
    bool in_kernel = trap_in_kernel(tf);
    struct trapframe *previous = current->tf;
    current->tf = tf;
    trap_dispatch(tf);
    current->tf = previous;

    // 内核可能正把一个节点接入链表，任意抢占会让别的进程看到更新到一半的结果。
    // 因此等到准备返回用户态时再检查调度请求。空闲进程有自己的检查循环。
    if (in_kernel)
        return;
    if (current->need_resched)
        schedule();
    // 本进程暂停在 schedule 期间，其他进程可能请求终止它，恢复运行后要再检查一次。
    if (current->flags & PF_EXITING)
        do_exit(-E_KILLED);
}
