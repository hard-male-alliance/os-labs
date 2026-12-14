#include <clock.h>
#include <default_sched.h>
#include <kmalloc.h>
#include <pmm.h>
#include <runqueue.h>
#include <stdio.h>
#include <string.h>

/*
 * "make replay" runs before proc_init, with IRQs masked. Drive the actual
 * policy callbacks and dispatch transaction with an explicit service clock.
 * The small private arena avoids using the boot stack for full PCBs. Normal
 * images never reference sched_replay, so --gc-sections drops the arena too.
 *
 * This isolates ordering and accounting from QEMU timing. schedmix and
 * schedshare exercise the complementary path: real traps, stacks and waits.
 */
enum { PEERS = 5, QUANTUM = 5, TICKS = 30000 };
static struct proc_struct peers[PEERS];
static struct run_queue queue;
static const struct sched_class *policy;

static void reset(const struct sched_class *sc)
{
    policy = sc;
    sc->init(&queue);
    queue.max_time_slice = QUANTUM;
    assert(sc->pick_next(&queue) == NULL);
    memset(peers, 0, sizeof(peers));
    for (unsigned int i = 0; i < PEERS; i++)
    {
        struct proc_struct *p = &peers[i];
        p->pid = i + 1;
        p->lab6_priority = 1;
        list_init(&p->run_link);
        skew_heap_init(&p->lab6_run_pool);
    }
}

static void ready(struct proc_struct *p)
{
    p->state = PROC_RUNNABLE;
    policy->enqueue(&queue, p);
    assert(p->rq == &queue);
}

static struct proc_struct *dispatch(void)
{
    if (queue.running)
        queue.running->need_resched = false;
    struct proc_struct *next = rq_dispatch(&queue, policy);
    if (next)
    {
        assert(next->rq == NULL && list_empty(&next->run_link));
        assert(!next->lab6_run_pool.parent && !next->lab6_run_pool.left &&
               !next->lab6_run_pool.right);
        next->runs++;
    }
    return next;
}

static void tick(void)
{
    struct proc_struct *p = queue.running;
    p->runtime += TICK_CYCLES;
    queue.ticks++;
    policy->proc_tick(&queue, p);
}

static void rr_turns(void)
{
    reset(&default_sched_class);
    struct proc_struct *a = &peers[0], *b = &peers[1];
    a->time_slice = 2;
    b->time_slice = QUANTUM + 1;
    ready(a);
    ready(b);
    assert(dispatch() == a && queue.proc_num == 1);
    tick();
    assert(!a->need_resched && a->time_slice == 1);
    assert(dispatch() == b && b->time_slice == QUANTUM); // A yielded.
    b->state = PROC_SLEEPING;
    assert(dispatch() == a && a->time_slice == 1);
    tick();
    assert(a->need_resched && a->time_slice == 0);
    assert(dispatch() == a && a->time_slice == QUANTUM);
    assert(queue.dispatches == 4 && queue.switches == 3);
    a->state = PROC_ZOMBIE;
    assert(dispatch() == NULL && queue.proc_num == 0);
    ready(b);
    assert(dispatch() == b);
    cprintf("RR: yield preserves 1 tick; sleep, reselect, idle, wake passed.\n");
}

static void stride_wrap(void)
{
    reset(&stride_sched_class);
    struct proc_struct *a = &peers[0], *b = &peers[1];
    a->lab6_stride = 0xfffffffeU;
    b->lab6_stride = 3;
    a->lab6_priority = 0;
    b->lab6_priority = ~0U;
    ready(a);
    ready(b);
    assert(dispatch() == a && a->lab6_stride == 0x7ffffffdU);
    a->state = PROC_SLEEPING;
    assert(dispatch() == b && b->lab6_stride == 4);

    // At weight UINT_MAX the increment saturates at one. Switch back to
    // unit weight after a tick, then leave the peer asleep for many wraps.
    tick();
    policy->reweight(&queue, b, 1);
    b->lab6_priority = 1;
    assert(b->lab6_stride == 3 + (1 + 4ULL * 0x7fffffffU) / QUANTUM);
    for (int i = 0; i < 13; i++)
        assert(dispatch() == b);
    b->state = PROC_ZOMBIE;
    assert(dispatch() == NULL);
    ready(a);
    assert(a->lab6_stride == queue.stride_base && dispatch() == a);
    cprintf("Stride: fffffffe before 00000003; zero/max weight, reprice, idle wake passed.\n");
}

static void long_spine(void)
{
    // Alternate a new minimum with a large key. Each pair pushes the old
    // root down one RIGHT edge; the next maximum traverses the entire spine.
    // Amortized O(log n) does not bound the stack needed by any one merge.
    enum { DEPTH = 2045, COUNT = 2 * DEPTH + 1 };
    struct proc_struct *jobs = kmalloc(COUNT * sizeof(*jobs));
    assert(jobs);
    memset(jobs, 0, COUNT * sizeof(*jobs));
    reset(&stride_sched_class);
    for (unsigned int i = 0; i < COUNT; i++)
    {
        jobs[i].pid = i + 1;
        jobs[i].lab6_priority = 1;
        list_init(&jobs[i].run_link);
    }
    for (unsigned int i = 0; i < DEPTH; i++)
    {
        ready(&jobs[DEPTH - i - 1]);
        ready(&jobs[DEPTH + i]);
    }
    unsigned int length = 0;
    for (skew_heap_entry_t *p = queue.lab6_run_pool; p; p = p->right)
        length++;
    assert(length == DEPTH);
    ready(&jobs[COUNT - 1]);
    // Taking an interior item by its PCB handle checks parent links, which
    // repeated remove-min operations alone would leave untested.
    policy->dequeue(&queue, &jobs[DEPTH]);
    ready(&jobs[DEPTH]);
    for (unsigned int i = 0; i < COUNT; i++)
    {
        assert(dispatch() == &jobs[i]);
        jobs[i].state = PROC_ZOMBIE;
    }
    assert(dispatch() == NULL && queue.proc_num == 0);
    kfree(jobs);
    cprintf("Heap: %u-node right spine, %u tasks drained in order.\n", length, COUNT);
}

static void check_winner(struct proc_struct *p, uint64_t pass[])
{
    // Independent oracle: a linear search over *unwrapped* pass values.
    // Agreement after hundreds of wraps exercises both ordering and removal.
    unsigned int best = 0;
    for (unsigned int i = 1; i < PEERS; i++)
        if (pass[i] < pass[best])
            best = i;
    assert(p == &peers[best]);
    pass[best] += 0x7fffffffU / (best + 1);
    assert((uint32_t)pass[best] == p->lab6_stride);
}

static void saturated(const struct sched_class *sc, uint32_t unit)
{
    reset(sc);
    uint64_t pass[PEERS] = {0};
    if (unit > 1)
        queue.min_vruntime = ~0ULL - 999;
    for (unsigned int i = 0; i < PEERS; i++)
    {
        peers[i].lab6_priority = unit * (i + 1);
        ready(&peers[i]);
    }
    for (unsigned int t = 0; t < TICKS; t++)
    {
        if (!queue.running || queue.running->need_resched)
        {
            struct proc_struct *p = dispatch();
            assert(p && queue.proc_num == PEERS - 1);
            if (sc == &stride_sched_class)
                check_winner(p, pass);
        }
        tick();
    }

    cprintf("service %s unit=%u ticks:", sc->name, unit);
    unsigned int total = 0;
    for (unsigned int i = 0; i < PEERS; i++)
    {
        unsigned int got = peers[i].runtime / TICK_CYCLES;
        unsigned int target = TICKS * (i + 1) / 15;
        if (sc == &default_sched_class)
            assert(got == TICKS / PEERS);
        if (sc == &stride_sched_class || sc == &cfs_sched_class)
            assert(got + QUANTUM >= target && got <= target + QUANTUM);
        cprintf(" %u", got);
        total += got;
    }
    assert(total == TICKS);
    cprintf("; dispatches=%llu switches=%llu\n", queue.dispatches, queue.switches);
}

static void voluntary(const struct sched_class *sc)
{
    reset(sc);
    ready(&peers[0]);
    ready(&peers[1]);
    // Force the same number of yield events. A uses a quarter of the CPU
    // service of B per turn. Only actual runtime varies; no IRQ is injected.
    for (int i = 0; i < 5000; i++)
    {
        struct proc_struct *p = dispatch();
        p->runtime += p == &peers[0] ? TICK_CYCLES / 4 : TICK_CYCLES;
    }
    cprintf("yield %s turns=%d:%d service_ticks=%llu:%llu\n", sc->name,
            peers[0].runs, peers[1].runs,
            peers[0].runtime / TICK_CYCLES, peers[1].runtime / TICK_CYCLES);
    if (sc == &stride_sched_class)
        assert(peers[0].runs == peers[1].runs);
    if (sc == &cfs_sched_class)
        assert(peers[0].runtime == peers[1].runtime);
}

static void repriced_service(void)
{
    reset(&cfs_sched_class);
    struct proc_struct *a = &peers[0], *b = &peers[1];
    ready(a);
    assert(dispatch() == a);
    a->runtime += TICK_CYCLES / 4;
    policy->reweight(&queue, a, 2);
    a->lab6_priority = 2;
    uint64_t paid = a->vruntime;
    ready(b);
    // B joins between ticks and inherits the frontier at the old price.
    // The following whole tick costs A twice its earlier quarter tick.
    assert(paid > 0 && b->vruntime == paid);
    tick();
    assert(a->vruntime == 3 * paid);
    cprintf("CFS: fractional service, mid-tick reweight and arrival passed.\n");
}

static void feedback(void)
{
    reset(&mlfq_sched_class);
    struct proc_struct *a = &peers[0], *b = &peers[1];
    ready(a);
    assert(dispatch() == a);
    for (unsigned int i = 0; i < 4; i++)
    {
        a->runtime += TICK_CYCLES / 4;
        assert(dispatch() == a);
    }
    // Four short turns use the whole top-level budget. A fresh arrival
    // must run first, and a sleeper must share the next periodic boost.
    assert(a->level == 1);
    ready(b);
    assert(a->need_resched && dispatch() == b);
    tick();
    assert(dispatch() == a);
    a->state = PROC_SLEEPING;
    assert(dispatch() == b);
    while (queue.ticks < 32)
    {
        tick();
        if (b->need_resched)
            assert(dispatch() == b);
    }
    ready(a);
    assert(a->level == 0 && b->level == 0 && a->boost_epoch == b->boost_epoch);
    cprintf("MLFQ: short yields, higher-level arrival and sleeper boost passed.\n");
}

void sched_replay(void)
{
    size_t pages = nr_free_pages(), bytes = kallocated();
    cprintf("scheduler replay: %d ticks, quantum %d, lottery seed 0\n", TICKS, QUANTUM);
    rr_turns();
    stride_wrap();
    long_spine();
    saturated(&default_sched_class, 1);
    saturated(&stride_sched_class, 1);
    saturated(&lottery_sched_class, 1);
    saturated(&cfs_sched_class, 1);
    saturated(&cfs_sched_class, ~0U / PEERS);
    voluntary(&stride_sched_class);
    voluntary(&cfs_sched_class);
    repriced_service();
    feedback();
    assert(nr_free_pages() == pages && kallocated() == bytes);
    cprintf("scheduler replay passed.\n");
}
