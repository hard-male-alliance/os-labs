#include <default_sched.h>
#include <runqueue.h>

// Stride turns a weight into a deterministic debt. Lottery instead buys
// tickets in a new draw for each turn. The expectation is the same; the
// waiting-time variance is observable even with equal-sized quanta.
static void lottery_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    rq_insert_before(rq, &rq->run_list, proc);
    refill_slice(rq, proc);
    rq->total_weight += task_weight(proc);
}

static void lottery_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    rq_unlink(rq, proc);
    rq->total_weight -= task_weight(proc);
}

static uint64_t draw(struct run_queue *rq)
{
    // Queue-local SplitMix64 (Steele, Lea & Flood; Vigna's fixed increment).
    // Seed zero makes a given event sequence reproducible. Even 4096 tasks
    // holding UINT32_MAX tickets each fit in one 64-bit draw.
    uint64_t bound = rq->total_weight;
    uint64_t threshold = -bound % bound;
    uint64_t x;
    do
    {
        x = (rq->lottery_seed += 0x9e3779b97f4a7c15ULL);
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
        x ^= x >> 31;
    } while (x < threshold);
    // The accepted interval contains a whole number of ticket sets.
    return x % bound;
}

static struct proc_struct *lottery_pick_next(struct run_queue *rq)
{
    if (rq->proc_num == 0)
        return NULL;
    uint64_t ticket = draw(rq);
    list_entry_t *head = &rq->run_list;
    for (list_entry_t *it = list_next(head); it != head; it = list_next(it))
    {
        struct proc_struct *proc = le2proc(it, run_link);
        if (ticket < task_weight(proc))
            return proc;
        ticket -= task_weight(proc);
    }
    panic("ticket outside runnable weight: %llu", rq->total_weight);
}

static void lottery_tick(struct run_queue *rq, struct proc_struct *proc)
{
    tick_slice(proc);
}

struct sched_class lottery_sched_class = {
    .name = "lottery_scheduler",
    .init = rq_init,
    .enqueue = lottery_enqueue,
    .dequeue = lottery_dequeue,
    .pick_next = lottery_pick_next,
    .proc_tick = lottery_tick,
};
