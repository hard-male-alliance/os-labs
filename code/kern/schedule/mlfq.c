#include <clock.h>
#include <default_sched.h>
#include <runqueue.h>

// The top queue buys low first-response latency. Jobs that keep consuming
// CPU move down to longer quanta. A periodic boost gives even a busy bottom
// queue another chance when a stream of short jobs keeps arriving.
#define BOOST_TICKS 32U

static void mlfq_init(struct run_queue *rq)
{
    rq_init(rq);
    for (unsigned int i = 0; i < MLFQ_LEVELS; i++)
        list_init(&rq->levels[i]);
}

static void grant(struct run_queue *rq, struct proc_struct *proc, unsigned int level)
{
    int quantum = 1 << level;
    proc->level = level;
    proc->boost_epoch = rq->ticks / BOOST_TICKS;
    proc->time_slice = quantum < rq->max_time_slice ? quantum : rq->max_time_slice;
    proc->level_end = proc->runtime + (uint64_t)proc->time_slice * TICK_CYCLES;
}

static void mlfq_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    // Measure the allotment with accumulated CPU service. Repeated yields
    // just before a tick cannot buy an endless series of top-level slices.
    // A sleeper that missed a boost joins the new epoch on its next wakeup.
    if (!proc->level_end || proc->boost_epoch != (uint32_t)(rq->ticks / BOOST_TICKS))
        grant(rq, proc, 0);
    else if (proc->runtime >= proc->level_end)
    {
        unsigned int next = proc->level + 1;
        grant(rq, proc, next < MLFQ_LEVELS ? next : proc->level);
    }

    rq_insert_before(rq, &rq->levels[proc->level], proc);
    if (rq->running && proc->level < rq->running->level)
        rq->running->need_resched = true;
}

static struct proc_struct *mlfq_pick_next(struct run_queue *rq)
{
    for (unsigned int i = 0; i < MLFQ_LEVELS; i++)
    {
        struct proc_struct *first = rq_first(&rq->levels[i]);
        if (first != NULL)
            return first;
    }
    return NULL;
}

static void boost(struct run_queue *rq)
{
    // Change the list containing each link, not its queue ownership. Walk
    // level zero first and save the successor before moving a lower node.
    for (unsigned int i = 0; i < MLFQ_LEVELS; i++)
    {
        list_entry_t *head = &rq->levels[i], *it = list_next(head);
        while (it != head)
        {
            struct proc_struct *proc = le2proc(it, run_link);
            it = list_next(it);
            grant(rq, proc, 0);
            if (i == 0)
                continue;
            list_del(&proc->run_link);
            list_add_before(&rq->levels[0], &proc->run_link);
        }
    }
}

static void mlfq_tick(struct run_queue *rq, struct proc_struct *proc)
{
    bool new_epoch = rq->ticks % BOOST_TICKS == 0;
    if (new_epoch)
        boost(rq);
    if (new_epoch || proc->runtime >= proc->level_end)
    {
        proc->time_slice = 0;
        proc->need_resched = true;
        return;
    }
    // An IRQ can land part-way through the runner's first tick. Expose a
    // rounded-up view to GDB; the exact service deadline governs demotion.
    proc->time_slice = (proc->level_end - proc->runtime + TICK_CYCLES - 1) / TICK_CYCLES;
}

struct sched_class mlfq_sched_class = {
    .name = "mlfq_scheduler",
    .init = mlfq_init,
    .enqueue = mlfq_enqueue,
    .dequeue = rq_unlink,
    .pick_next = mlfq_pick_next,
    .proc_tick = mlfq_tick,
};
