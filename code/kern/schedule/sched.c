#include <assert.h>
#include <default_sched.h>
#include <proc.h>
#include <riscv.h>
#include <runqueue.h>
#include <stdio.h>
#include <sync.h>

// The build supplies a class symbol, not a chain of policy tests in the
// interrupt path. Keep a working default for builds outside the Makefile.
#ifndef SCHED_CLASS
#define SCHED_CLASS stride_sched_class
#endif

static const struct sched_class *sched_class;
static struct run_queue rq;
static uint64_t exec_start;

void sched_init(void)
{
    sched_class = &SCHED_CLASS;
    sched_class->init(&rq);
    cprintf("sched class: %s\n", sched_class->name);
#ifdef SCHED_REPLAY
    sched_replay();
#endif
}

// Report once, after reaping: an SBI console call per tick would change the
// workload. A dispatch can reselect its owner; only actual changes of owner
// (including idle transitions) go through switch_to.
void sched_report(void)
{
    assert(rq.running == current && current == initproc && rq.proc_num == 0);
    cprintf("scheduler: quantum=%d ticks=%llu dispatches=%llu switches=%llu ready=%u\n",
            rq.max_time_slice, rq.ticks, rq.dispatches, rq.switches, rq.proc_num);
}

// exec_start is the boundary between the service already in runtime and
// the open interval on this hart. A read does not consume that interval.
// Wall time spent sleeping or waiting in the run queue is never charged.
uint64_t sched_runtime(void)
{
    return current->runtime + (rdtime() - exec_start);
}

static void account_current(void)
{
    uint64_t now = rdtime();
    current->runtime += now - exec_start;
    exec_start = now;
}

void sched_set_priority(uint32_t priority)
{
    // Called from the current task's syscall with interrupts masked. Charge
    // the old price first; the callback sees both old and new weights.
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
    // Idle never competes for a budget. A tick also gives the idle loop a
    // chance to pick up work when an interrupt supplied a new ready task.
    if (proc == idleproc)
    {
        proc->need_resched = true;
        return;
    }
    account_current();
    rq.ticks++;
    sched_class->proc_tick(&rq, proc);
}

void wakeup_proc(struct proc_struct *proc)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    assert(proc->state != PROC_ZOMBIE);
    if (proc->state != PROC_RUNNABLE)
    {
        // Publish the state and queue membership as one transition. A wakeup
        // racing with the caller's own sleep can cancel the sleep before it
        // gives up the CPU; schedule() will enqueue that runner exactly once.
        proc->state = PROC_RUNNABLE;
        proc->wait_state = 0;
        if (proc != current && proc != idleproc)
        {
            // An arriving short job may compete on remaining CPU service
            // midway through a tick. Give the policy a fresh measurement.
            if (current != idleproc)
                account_current();
            sched_class->enqueue(&rq, proc);
        }
        if (current == idleproc)
            idleproc->need_resched = true;
    }
    local_intr_restore(intr_flag);
}

//LAB4 function3 2413077 2410824 2413174
void schedule(void)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    current->need_resched = false;
    if (current != idleproc)
        account_current();

    // Only the dispatch transaction touches ready membership. In particular
    // a waiter or zombie must never reappear just because it called schedule.
    struct proc_struct *next = rq_dispatch(&rq, sched_class);
    if (next == NULL)
        next = idleproc;
    next->runs++;

    // The accounting boundary must precede the switch. A's call to proc_run(B)
    // returns on A's stack when A is scheduled *again*, possibly much later.
    // Reselecting A also starts a fresh interval, without a context switch.
    exec_start = rdtime();
    if (next != current)
        proc_run(next);
    local_intr_restore(intr_flag);
}
