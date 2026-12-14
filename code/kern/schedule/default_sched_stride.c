#include <default_sched.h>
#include <runqueue.h>

//lab6 function3 2413077 2410824 2413174
/*
 * The handout calls the accumulated pass "lab6_stride". In the original
 * paper, stride is the *increment*. The minimum pass wins; a larger weight
 * buys a smaller increment, hence a shorter wait for the next turn.
 *
 * A dispatch advances only the minimum, by at most BIG_STRIDE. Starting
 * together, the candidates therefore stay within an arc shorter than half
 * the uint32_t ring. Exactly half a turn would have no unique direction.
 */
#define BIG_STRIDE 0x7fffffffU

static uint32_t stride_step(uint32_t weight)
{
    uint32_t step = BIG_STRIDE / (weight ? weight : 1);
    // Even the largest representable weight must make forward progress.
    return step ? step : 1;
}

static int proc_stride_comp_f(void *a, void *b)
{
    const struct proc_struct *p = le2proc(a, lab6_run_pool);
    const struct proc_struct *q = le2proc(b, lab6_run_pool);
    uint32_t distance = p->lab6_stride - q->lab6_stride;

    // Subtract *unsigned* first: 0xfffffffe precedes 3 by five steps.
    // skew_heap_merge tests for exactly -1, not just any negative value.
    if (distance != 0)
        return (distance > BIG_STRIDE) ? -1 : 1;
    return (p->pid > q->pid) - (p->pid < q->pid);
}

static void stride_init(struct run_queue *rq)
{
    rq_init(rq);
}

static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    rq_attach(rq, proc);
    refill_slice(rq, proc);

    // A requeued runner has already paid for this turn. A new task or a
    // sleeper may be many wraps behind: start it at the last winning pass.
    // Comparing its stale key first would assume the very bound we need.
    if (rq->dispatches != 0 && proc != rq->running)
        proc->lab6_stride = rq->stride_base;
    rq->lab6_run_pool = skew_heap_insert(rq->lab6_run_pool, &proc->lab6_run_pool,
                                         proc_stride_comp_f);
}

static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    rq_detach(rq, proc);
    rq->lab6_run_pool = skew_heap_remove(rq->lab6_run_pool, &proc->lab6_run_pool,
                                         proc_stride_comp_f);
    // remove() repairs the remaining heap but leaves the old links in proc.
    // Clearing them makes a stopped PCB intelligible in the debugger.
    skew_heap_init(&proc->lab6_run_pool);
}

static struct proc_struct *stride_pick_next(struct run_queue *rq)
{
    if (rq->lab6_run_pool == NULL)
        return NULL;

    struct proc_struct *next = le2proc(rq->lab6_run_pool, lab6_run_pool);
    uint32_t step = stride_step(next->lab6_priority);
    rq->stride_base = next->lab6_stride;
    rq->stride_quantum = next->time_slice;
    rq->stride_charge = (uint64_t)step * rq->stride_quantum;
    next->lab6_stride += step;

    // This is a reservation, not a read-only peek. The core removes this
    // exact root next. Its two subheaps are still ordered; remove() merges
    // them without comparing against the just-modified key.
    return next;
}

static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    tick_slice(proc);
}

static void stride_reweight(struct run_queue *rq, struct proc_struct *proc, uint32_t weight)
{
    // fork() returns to a child *after* its initial dispatch. If it sets a
    // weight immediately, charging the whole first slice at weight 1 biases
    // short experiments. Reprice only the ticks still reserved. Accumulate
    // step*ticks before dividing so repeated changes cannot round away debt.
    uint64_t left = proc->time_slice;
    rq->stride_charge -= left * stride_step(proc->lab6_priority);
    rq->stride_charge += left * stride_step(weight);
    proc->lab6_stride = rq->stride_base + rq->stride_charge / rq->stride_quantum;
}

struct sched_class stride_sched_class = {
    .name = "stride_scheduler",
    .init = stride_init,
    .enqueue = stride_enqueue,
    .dequeue = stride_dequeue,
    .pick_next = stride_pick_next,
    .proc_tick = stride_proc_tick,
    .reweight = stride_reweight,
};
