#include <clock.h>
#include <default_sched.h>
#include <runqueue.h>

/*
 * Five policies, one list. FIFO never sorts. SJF, SRTF and fixed priority
 * have keys that stay constant while waiting: insert in order, preserving
 * FIFO ties. HRRN's ratios change as tasks wait, so compare at dispatch.
 * The O(n) operations here are explicit trade-offs for the small lab queues.
 */
static void fifo_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    rq_insert_before(rq, &rq->run_list, proc);
}

static struct proc_struct *head(struct run_queue *rq)
{
    return rq_first(&rq->run_list);
}

static void nonpreemptive_tick(struct run_queue *rq, struct proc_struct *proc)
{
    // The core still counts CPU time. Only exit, block or an explicit yield
    // ends a turn. In particular, a spinning owner can hold the CPU forever.
}

struct sched_class fifo_sched_class = {
    .name = "fifo_scheduler",
    .init = rq_init,
    .enqueue = fifo_enqueue,
    .dequeue = rq_unlink,
    .pick_next = head,
    .proc_tick = nonpreemptive_tick,
};

typedef uint64_t (*rank_fn)(const struct proc_struct *);

static void insert_ordered(struct run_queue *rq, struct proc_struct *proc, rank_fn rank)
{
    uint64_t key = rank(proc);
    list_entry_t *pos = list_next(&rq->run_list);
    while (pos != &rq->run_list && rank(le2proc(pos, run_link)) <= key)
        pos = list_next(pos);
    rq_insert_before(rq, pos, proc);
}

// Place unknown jobs after those with an estimate. A 64-bit sentinel keeps
// the whole range of 32-bit hints available through fork_job().
#define UNKNOWN (~0ULL)

static uint64_t job_size(const struct proc_struct *proc)
{
    return proc->burst_estimate ? proc->burst_estimate : UNKNOWN;
}

static void sjf_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    insert_ordered(rq, proc, job_size);
}

struct sched_class sjf_sched_class = {
    .name = "sjf_scheduler",
    .init = rq_init,
    .enqueue = sjf_enqueue,
    .dequeue = rq_unlink,
    .pick_next = head,
    .proc_tick = nonpreemptive_tick,
};

static uint64_t remaining(const struct proc_struct *proc)
{
    // A prediction is a hint, not an execution limit. An overrun joins the
    // unknown-size RR tier instead of acquiring permanent rank zero.
    uint64_t estimate = (uint64_t)proc->burst_estimate * TICK_CYCLES;
    return estimate > proc->runtime ? estimate - proc->runtime : UNKNOWN;
}

static void srtf_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    insert_ordered(rq, proc, remaining);
    refill_slice(rq, proc);
    // fork_job can introduce a shorter competitor *between* timer IRQs.
    // The enclosing syscall already has a safe user-mode return path.
    if (rq->running && remaining(proc) < remaining(rq->running))
        rq->running->need_resched = true;
}

static void srtf_tick(struct run_queue *rq, struct proc_struct *proc)
{
    if (remaining(proc) != UNKNOWN)
        return;
    tick_slice(proc);
    struct proc_struct *peer = head(rq);
    if (peer && remaining(peer) != UNKNOWN)
        proc->need_resched = true;
}

struct sched_class srtf_sched_class = {
    .name = "srtf_scheduler",
    .init = rq_init,
    .enqueue = srtf_enqueue,
    .dequeue = rq_unlink,
    .pick_next = head,
    .proc_tick = srtf_tick,
};

static uint64_t priority_rank(const struct proc_struct *proc)
{
    return ~task_weight(proc);
}

static void prio_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    insert_ordered(rq, proc, priority_rank);
    refill_slice(rq, proc);
    if (rq->running && task_weight(proc) > task_weight(rq->running))
        rq->running->need_resched = true;
}

static void prio_reweight(struct run_queue *rq, struct proc_struct *proc, uint32_t weight)
{
    struct proc_struct *peer = head(rq);
    if (peer && task_weight(peer) > weight)
        proc->need_resched = true;
}

static void prio_tick(struct run_queue *rq, struct proc_struct *proc)
{
    // Strict priority between levels, RR within a level. Unlike a weight
    // in Stride, a higher rank can keep a lower class waiting indefinitely.
    tick_slice(proc);
}

struct sched_class prio_sched_class = {
    .name = "prio_scheduler",
    .init = rq_init,
    .enqueue = prio_enqueue,
    .dequeue = rq_unlink,
    .pick_next = head,
    .proc_tick = prio_tick,
    .reweight = prio_reweight,
};

static void hrrn_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    proc->ready_since = rq->ticks;
    fifo_enqueue(rq, proc);
}

static uint32_t service_hint(const struct proc_struct *proc)
{
    return proc->burst_estimate ? proc->burst_estimate : MAX_TIME_SLICE;
}

static struct proc_struct *hrrn_pick_next(struct run_queue *rq)
{
    struct proc_struct *best = head(rq);
    if (best == NULL)
        return NULL;

    // Maximize (wait + service) / service = 1 + wait / service. Compare
    // fractions exactly without floating point; even a 64-bit wait times a
    // 32-bit hint fits the widened product. Equal ratios retain FIFO order.
    list_entry_t *end = &rq->run_list;
    for (list_entry_t *it = list_next(&best->run_link); it != end; it = list_next(it))
    {
        struct proc_struct *p = le2proc(it, run_link);
        __uint128_t wait = rq->ticks - p->ready_since;
        __uint128_t best_wait = rq->ticks - best->ready_since;
        if (wait * service_hint(best) > best_wait * service_hint(p))
            best = p;
    }
    return best;
}

struct sched_class hrrn_sched_class = {
    .name = "hrrn_scheduler",
    .init = rq_init,
    .enqueue = hrrn_enqueue,
    .dequeue = rq_unlink,
    .pick_next = hrrn_pick_next,
    .proc_tick = nonpreemptive_tick,
};
