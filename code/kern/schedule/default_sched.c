#include <default_sched.h>
#include <runqueue.h>

//lab6 function2 2413077 2410824 2413174
static void RR_init(struct run_queue *rq)
{
    rq_init(rq);
}

static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    // Both a wakeup and a runnable task returning its CPU join the tail.
    // During A's turn, [B, C] therefore becomes [B, C, A] on expiry.
    rq_insert_before(rq, &rq->run_list, proc);
    refill_slice(rq, proc);
}

static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    // Remove by handle, not by assuming that every removal is a pop.
    // proc_list and the PID hash still own their *other* links in the PCB.
    rq_unlink(rq, proc);
}

static struct proc_struct *RR_pick_next(struct run_queue *rq)
{
    // A pick and a dequeue are separate class contracts. Returning NULL
    // lets the core select idle without storing idle in every ready queue.
    return rq_first(&rq->run_list);
}

static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    // A tick can interrupt kernel code that still owns transient state.
    // Request a dispatch; the trap return path decides when it is safe.
    tick_slice(proc);
}

struct sched_class default_sched_class = {
    .name = "RR_scheduler",
    .init = RR_init,
    .enqueue = RR_enqueue,
    .dequeue = RR_dequeue,
    .pick_next = RR_pick_next,
    .proc_tick = RR_proc_tick,
};
