#include <clock.h>
#include <default_sched.h>
#include <runqueue.h>

/*
 * Lab 6, Challenge 2: classic CFS, one hart, one level of tasks. The task
 * with the least service per unit of weight is owed the CPU next.
 * Linux 6.1 (kernel/sched/fair.c, __pick_first_entity) keeps a cached
 * leftmost node in an rbtree; this lab only needs the minimum and removal
 * by handle, so the existing intrusive skew heap supplies both operations.
 * The heap gives amortized rather than worst-case logarithmic updates.
 */

// A 10 ms tick contributes at least one virtual unit even at UINT32_MAX
// weight (100000 * 65536 > 2^32). Nearby timestamps can cross zero: the
// signed difference orders them while their separation is below 2^63.
#define VUNIT (1ULL << 16)

static bool before(uint64_t a, uint64_t b)
{
    return (int64_t)(a - b) < 0;
}

static int cfs_compare(void *a, void *b)
{
    const struct proc_struct *p = le2proc(a, lab6_run_pool);
    const struct proc_struct *q = le2proc(b, lab6_run_pool);
    if (p->vruntime != q->vruntime)
        return before(p->vruntime, q->vruntime) ? -1 : 1;
    // A stable tie-break makes a trace reproducible.  skew_heap_merge
    // tests for exactly -1, so returning the PID difference would be wrong.
    return (p->pid > q->pid) - (p->pid < q->pid);
}

static struct proc_struct *first(const struct run_queue *rq)
{
    return rq->lab6_run_pool ? le2proc(rq->lab6_run_pool, lab6_run_pool) : NULL;
}

static void account(struct proc_struct *proc)
{
    // The core counts time on CPU, not time since the last wakeup.  Charging
    // a delta here pays for a short yield and makes a tick followed by an
    // immediate requeue idempotent.  Only an off-heap key may change.
    uint64_t elapsed = proc->runtime - proc->accounted_runtime;
    if (elapsed == 0)
        return;
    // Carry the remainder: four quarter-tick yields must cost exactly one
    // full tick, even when the weight is too large to charge each part.
    uint32_t weight = task_weight(proc);
    uint64_t scaled = elapsed * VUNIT + proc->vruntime_remainder;
    proc->vruntime += scaled / weight;
    proc->vruntime_remainder = scaled % weight;
    proc->accounted_runtime = proc->runtime;
}

static void update_curr(struct run_queue *rq, struct proc_struct *proc)
{
    account(proc);
    // The runner is outside the heap.  Both it and the best waiting peer
    // bound the frontier. Advance it on a weight change too: another task
    // may arrive before the next timer tick.
    const struct proc_struct *peer = first(rq);
    rq->min_vruntime = proc->vruntime;
    if (peer && before(peer->vruntime, proc->vruntime))
        rq->min_vruntime = peer->vruntime;
}

static void cfs_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    rq_attach(rq, proc);
    // Fork can happen between ticks. Bring the frontier up to the exact
    // admission time before deciding how much history a newcomer inherits.
    if (rq->running && proc != rq->running)
        update_curr(rq, rq->running);
    account(proc);
    // A sleeper keeps any service it already owes.  A new task or one
    // that slept through many rounds starts at today's frontier instead
    // of replaying the CPU's entire history as catch-up credit.
    if (proc->runtime == 0 || before(proc->vruntime, rq->min_vruntime))
    {
        proc->vruntime = rq->min_vruntime;
        proc->vruntime_remainder = 0;
    }

    rq->lab6_run_pool = skew_heap_insert(rq->lab6_run_pool, &proc->lab6_run_pool, cfs_compare);
    rq->total_weight += task_weight(proc);
}

static void cfs_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    rq_detach(rq, proc);
    rq->lab6_run_pool = skew_heap_remove(rq->lab6_run_pool, &proc->lab6_run_pool, cfs_compare);
    skew_heap_init(&proc->lab6_run_pool);
    rq->total_weight -= task_weight(proc);
}

static uint64_t period(const struct run_queue *rq, unsigned int nr)
{
    // Stretch the target latency under load: each peer needs at least
    // one timer interrupt before the kernel can preempt it.
    unsigned int target = rq->max_time_slice;
    return nr > target ? nr : target;
}

static int budget(const struct run_queue *rq, unsigned int nr, uint32_t weight, uint64_t load)
{
    // Round up to a whole tick. Cap the interval between scheduling
    // decisions under contention; vruntime sets the long-run CPU share.
    int slice = (period(rq, nr) * weight + load - 1) / load;
    return slice < rq->max_time_slice ? slice : rq->max_time_slice;
}

static struct proc_struct *cfs_pick_next(struct run_queue *rq)
{
    struct proc_struct *next = first(rq);
    if (next == NULL)
        return NULL;

    // This is the last instant when total_weight includes the winner.
    rq->min_vruntime = next->vruntime;
    next->time_slice = budget(rq, rq->proc_num, task_weight(next), rq->total_weight);
    return next;
}

static void cfs_reweight(struct run_queue *rq, struct proc_struct *proc, uint32_t new_weight)
{
    // Pay for all service so far at the OLD rate.  A change may shorten
    // this turn, but repeating the syscall must never refill the budget.
    update_curr(rq, proc);
    // Rescale the old fraction (remainder / weight) to the new denominator.
    proc->vruntime_remainder = (uint64_t)proc->vruntime_remainder * new_weight / task_weight(proc);
    int slice = budget(rq, rq->proc_num + 1, new_weight, rq->total_weight + new_weight);
    if (slice < proc->time_slice)
        proc->time_slice = slice;
}

static void cfs_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    update_curr(rq, proc);
    if (proc->time_slice > 0)
        proc->time_slice--;

    // Keep charging a sole runner, but skip a pointless context selection.
    // The expired budget stays at zero so a new peer gets a vote next tick.
    if (rq->proc_num == 0)
        return;

    // A wakeup or a weight change can make the original budget too long.
    // One ideal virtual slice is identical for all tasks: the weight in
    // the real-time budget cancels the inverse weight in account().
    uint64_t load = rq->total_weight + task_weight(proc);
    uint64_t granularity = period(rq, rq->proc_num + 1) * TICK_CYCLES * VUNIT / load;
    if (proc->time_slice == 0 || proc->vruntime - rq->min_vruntime > granularity)
        proc->need_resched = true;
}

struct sched_class cfs_sched_class = {
    .name = "cfs_scheduler",
    .init = rq_init,
    .enqueue = cfs_enqueue,
    .dequeue = cfs_dequeue,
    .pick_next = cfs_pick_next,
    .proc_tick = cfs_proc_tick,
    .reweight = cfs_reweight,
};
