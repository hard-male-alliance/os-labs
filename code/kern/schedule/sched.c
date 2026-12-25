#include <assert.h>
#include <default_sched.h>
#include <proc.h>
#include <riscv.h>
#include <runqueue.h>
#include <stdio.h>
#include <sync.h>

/*
 * 第一次读调度代码，可以跟着一次轮转走。假设只有一颗处理器，进程 A 正在用户态运行，B 在排队。
 * 进程是运行中的程序实例。同一份程序启动两次，就可以有两个进程，各自记住执行到了哪里。
 * 用户态是应用程序通常运行的权限级别。内核态权限更高，能管理硬件和进程。
 * “就绪”表示已经能运行，只差处理器。内核决定下一刻让谁运行，这个决定就叫调度。
 *
 * 轮转调度给每个进程一段连续使用处理器的额度，叫时间片。内核每收到一次定时器中断，
 * 就记一个节拍，简称一拍。这里默认一片有 5 拍，每拍约 10 毫秒。
 *
 * 1. A 只剩最后一拍。定时器打断 A，trap.c 的 interrupt_handler 通知下面的
 *    sched_class_proc_tick。轮转策略调用 tick_slice，把 A 的余量从 1 减到 0。
 * 2. 处理器已进入内核处理中断，当前进程仍是 A。need_resched 只是一个请求。
 *    等 trap 准备返回用户态时，才会调用本文件的 schedule。
 * 3. 在 runqueue.h 的 rq_dispatch 里，A 先排到 B 后面。选中并摘下 B 后，
 *    队列里只剩 A。队列人数从 1 变成 2，再回到 1，B 已经不用排队了。
 * 4. proc.c 的 proc_run 切换到 B，switch.S 保存 A 的寄存器并恢复 B 的寄存器。
 *    寄存器是处理器内部暂存数值的小块空间，其中有些存着返回地址或栈的位置。
 *    下次轮到 A 时，它能接着上次停下的位置继续执行。
 *
 * 若只有 A 能运行，第 3 步会把 A 放回队列又立刻取出来。调度发生了一次，
 * 进程却没有更换。可以对照下面 sched_report 打印的 dispatches 和 switches。
 *
 * 可以在实验目录运行 make replay，对照 replay.c 的 rr_turns 观察 A 提前让出时有何不同。
 */

// 构建时把所选策略的函数表名填入 SCHED_CLASS，时钟中断里就能直接调用。
// 没有传入这个宏时，默认按 Stride（步长调度）分配处理器。
#ifndef SCHED_CLASS
#define SCHED_CLASS stride_sched_class
#endif

// sched_class 指向一组函数。以 sched_class->init(&rq) 为例，箭头从指针指向的结构体中
// 取出 init 函数，再把队列 rq 的地址传给它。选择轮转策略时实际调用的是 RR_init。
static const struct sched_class *sched_class;
static struct run_queue rq;
static uint64_t exec_start;

// 内核启动时初始化一次。回放模式还会用预先安排好的事件检查各个策略。
void sched_init(void)
{
    sched_class = &SCHED_CLASS;
    sched_class->init(&rq);
    cprintf("sched class: %s\n", sched_class->name);
#ifdef SCHED_REPLAY
    sched_replay();
#endif
}

// 等子进程全部回收后再打印一次统计。每拍都通过固件接口 SBI 打印会耗时，干扰测量。
// 例如只有 A 就绪，连续两轮都选到 A，选中次数会增加，切换次数却不增加。
void sched_report(void)
{
    assert(rq.running == current && current == initproc && rq.proc_num == 0);
    cprintf("scheduler: quantum=%d ticks=%llu dispatches=%llu switches=%llu ready=%u\n",
            rq.max_time_slice, rq.ticks, rq.dispatches, rq.switches, rq.proc_num);
}

// runtime 保存已结算的运行时间。再加上从 exec_start 到现在的这一段，才是当前总量。
// rdtime 读的是硬件计时器，单位与调度节拍不同。查询不会修改记录，排队和睡眠期间也不累加。
uint64_t sched_runtime(void)
{
    return current->runtime + (rdtime() - exec_start);
}

// 与只读查询不同，结算后要把起点挪到现在，下一次才不会重复计算。
static void account_current(void)
{
    uint64_t now = rdtime();
    current->runtime += now - exec_start;
    exec_start = now;
}

void sched_set_priority(uint32_t priority)
{
    // 当前进程通过系统调用改权重，此时中断已屏蔽。零按 1 处理，避免以后除以零。
    // 先让策略同时看到旧值和新值，处理本轮已经用掉的部分，最后才覆盖旧值。
    uint32_t weight = priority ? priority : 1;
    if (weight == current->lab6_priority)
        return;
    if (sched_class->reweight != NULL)
    {
        account_current();
        sched_class->reweight(&rq, current, weight);
    }
    current->lab6_priority = weight;
}

void sched_class_proc_tick(struct proc_struct *proc)
{
    // 没人可运行时由空闲进程占位，它不消耗普通进程的时间片。
    // 提醒空闲循环再检查一次，因为中断处理期间可能已有进程被唤醒。
    if (proc == idleproc)
    {
        proc->need_resched = true;
        return;
    }
    // 先更新实际用时，再交给策略处理这一拍。rq.ticks 只统计非空闲节拍，
    // 区别于时钟驱动中也会在空闲时增加的全局 ticks。
    account_current();
    rq.ticks++;
    sched_class->proc_tick(&rq, proc);
}

// 唤醒只让进程获得竞争处理器的资格，真正开始运行要等调度器选中它。
void wakeup_proc(struct proc_struct *proc)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    assert(proc->state != PROC_ZOMBIE);
    if (proc->state != PROC_RUNNABLE)
    {
        // 把“改为可运行”和“入队”放在同一段关中断的代码里。
        // 进程可能刚标记自己要睡眠，还没交出处理器就被唤醒。若它仍是 current，
        // 这里跳过入队，稍后 schedule 会处理它，防止同一进程排两次队。
        proc->state = PROC_RUNNABLE;
        proc->wait_state = 0;
        if (proc != current && proc != idleproc)
        {
            // 新任务可能在两次时钟中断之间到达。先更新当前进程已用的时间，
            // 最短剩余时间等策略才能用最新的数值判断要不要抢占。
            if (current != idleproc)
                account_current();
            sched_class->enqueue(&rq, proc);
        }
        if (current == idleproc)
            idleproc->need_resched = true;
    }
    local_intr_restore(intr_flag);
}

//LAB4 function3 2413077 2410824 2413174  选择下一位运行者
void schedule(void)
{
    bool intr_flag;
    // 先记住原来的中断状态。外层若已关中断，退出时也要保持关闭。
    local_intr_save(intr_flag);
    // 这次调用已经在处理换人的请求，先把标志清掉。下一次请求再把它置为真。
    current->need_resched = false;
    if (current != idleproc)
        account_current();

    // rq_dispatch 只把仍能运行的原进程放回队列。睡眠中的进程在等事件，
    // 僵尸进程已退出、只等父进程回收，两者都不能在这里重新入队。队列为空才运行 idleproc。
    struct proc_struct *next = rq_dispatch(&rq, sched_class);
    if (next == NULL)
        next = idleproc;
    next->runs++;

    // 必须在切换前设置新一轮的计时起点。假设 A 调用 proc_run(B)，处理器就转去执行 B，
    // 直到以后再次选中 A，才会回到 A 的栈上继续这次调用。若仍选 A，也要重新计时。
    exec_start = rdtime();
    if (next != current)
        proc_run(next);
    local_intr_restore(intr_flag);
}
