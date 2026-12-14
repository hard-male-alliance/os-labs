#ifndef __KERN_SCHEDULE_RUNQUEUE_H__
#define __KERN_SCHEDULE_RUNQUEUE_H__

#include <assert.h>
#include <proc.h>
#include <sched.h>

// Keep the policy-independent part of membership in one place. A singleton
// heap node has no parent and no children, just like a detached node: testing
// those three pointers cannot detect a second insertion. The PCB's rq can.
static inline void rq_init(struct run_queue *rq)
{
    *rq = (struct run_queue){.max_time_slice = MAX_TIME_SLICE};
    list_init(&rq->run_list);
}

static inline void rq_attach(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == NULL);
    proc->rq = rq;
    rq->proc_num++;
}

static inline void rq_detach(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq && rq->proc_num > 0);
    proc->rq = NULL;
    rq->proc_num--;
}

// A circular list has a permanent sentinel. Adding just *before* it appends
// at the tail even when empty. Deletion restores a self-link, the detached
// representation expected by the next enqueue (including a voluntary yield).
static inline void rq_insert_before(struct run_queue *rq, list_entry_t *pos, struct proc_struct *proc)
{
    assert(list_empty(&proc->run_link));
    rq_attach(rq, proc);
    list_add_before(pos, &proc->run_link);
}

static inline void rq_unlink(struct run_queue *rq, struct proc_struct *proc)
{
    assert(!list_empty(&proc->run_link));
    rq_detach(rq, proc);
    list_del_init(&proc->run_link);
}

static inline struct proc_struct *rq_first(list_entry_t *head)
{
    return list_empty(head) ? NULL : le2proc(list_next(head), run_link);
}

// RR and Stride differ in *who* earns a turn, not in how a turn ends.
// Preserve a partial slice across blocking and yield: a short wait should
// never give the caller a fresh quantum on every trip through schedule().
static inline void refill_slice(struct run_queue *rq, struct proc_struct *proc)
{
    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice)
        proc->time_slice = rq->max_time_slice;
}

static inline void tick_slice(struct proc_struct *proc)
{
    if (proc->time_slice > 1)
    {
        proc->time_slice--;
        return;
    }
    // A second kernel tick can precede the next return to user mode.
    // Saturate at zero and keep the request pending until schedule().
    proc->time_slice = 0;
    proc->need_resched = true;
}

static inline uint32_t task_weight(const struct proc_struct *proc)
{
    return proc->lab6_priority ? proc->lab6_priority : 1;
}

// Both live scheduling and deterministic replay use this exact transaction.
// running still names the previous owner during enqueue: policies can tell a
// returning runner from a new arrival. NULL denotes the idle interval.
static inline struct proc_struct *rq_dispatch(struct run_queue *rq, const struct sched_class *policy)
{
    struct proc_struct *prev = rq->running;
    if (prev != NULL && prev->state == PROC_RUNNABLE)
        policy->enqueue(rq, prev);

    struct proc_struct *next = policy->pick_next(rq);
    if (next != NULL)
    {
        assert(next->state == PROC_RUNNABLE);
        policy->dequeue(rq, next);
        rq->dispatches++;
    }
    if (prev != next)
        rq->switches++;
    rq->running = next;
    return next;
}

void sched_replay(void);

#endif
