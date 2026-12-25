#include <clock.h>
#include <default_sched.h>
#include <kmalloc.h>
#include <pmm.h>
#include <runqueue.h>
#include <stdio.h>
#include <string.h>

/*
 * 运行 make replay 会在初始化真实进程之前、关闭中断时执行这组测试。
 * 用一份独立的队列和进程控制块，手动推进时间，仍调用实际的策略和调度函数。
 * 这些大结构体放在静态存储区，避免占满启动栈。普通构建未引用回放入口，链接器会一并移除它们。
 * 这样可以排除模拟器 QEMU 运行速度的影响。要观察真实的中断、栈切换和等待，再看用户程序
 * schedmix 与 schedshare。
 */
enum { PEERS = 5, QUANTUM = 5, TICKS = 30000 };
static struct proc_struct peers[PEERS];
static struct run_queue queue;
static const struct sched_class *policy;

// 每个用例从空队列重新开始。五个模拟进程编号为 1 到 5，权重相同，尚未入队。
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

// 模拟进程就绪。入队之后检查它有没有登记到正确的队列。
static void ready(struct proc_struct *p)
{
    p->state = PROC_RUNNABLE;
    policy->enqueue(&queue, p);
    assert(p->rq == &queue);
}

// 与真实调度共用选人逻辑，省略实际切换栈的步骤。获选者应已从链表或堆中完全摘下。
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

// 模拟一个完整节拍。先更新进程用时和队列时钟，再让策略决定是否请求换人。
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
    // A 带着剩余的两拍入队，B 的余量超过上限，应当重置为一个标准时间片。
    a->time_slice = 2;
    b->time_slice = QUANTUM + 1;
    ready(a);
    ready(b);
    assert(dispatch() == a && queue.proc_num == 1);
    tick();
    assert(!a->need_resched && a->time_slice == 1);
    assert(dispatch() == b && b->time_slice == QUANTUM);  // A 主动让出，轮到 B。
    // B 睡眠后只剩 A。A 用完余量后再次选中自己，选中次数比切换次数多一次。
    b->state = PROC_SLEEPING;
    assert(dispatch() == a && a->time_slice == 1);
    tick();
    assert(a->need_resched && a->time_slice == 0);
    assert(dispatch() == a && a->time_slice == QUANTUM);
    assert(queue.dispatches == 4 && queue.switches == 3);
    // A 退出时 B 还在睡，队列应转为空闲。唤醒 B 才能重新运行。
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
    // 故意把两个累计值放在 32 位回绕点两侧。A 距离 B 还有 5 步，应先选 A。
    a->lab6_stride = 0xfffffffeU;
    b->lab6_stride = 3;
    a->lab6_priority = 0;
    b->lab6_priority = ~0U;
    ready(a);
    ready(b);
    assert(dispatch() == a && a->lab6_stride == 0x7ffffffdU);
    a->state = PROC_SLEEPING;
    assert(dispatch() == b && b->lab6_stride == 4);

    // 最大权重时步长仍至少是 1。B 运行一拍后将权重改回 1，剩余四拍按新步长结算。
    // 让 A 睡过多次回绕，醒来后应使用最近的基准值。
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
    // 交替插入新的最小值和大值，每一对都会把旧根向右推下一层。再插入最大值时就要走完整条右链。
    // 这能检验极端情况下合并会不会耗尽内核栈，平均复杂度无法说明单次需要多少栈空间。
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
    // 依次放入一个更小的进程号和一个更大的进程号。小号成为新根，大号让合并时左右子树对换。
    // 这样前一轮的树就接到了右边，可以逐次造出一条很长的右链。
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
    // 直接凭进程控制块删除堆内部的节点，再把它插回去，检查父指针是否正确。
    // 如果一直只删除根节点，就测不到这种情况。
    policy->dequeue(&queue, &jobs[DEPTH]);
    ready(&jobs[DEPTH]);
    // 累计值相同时进程号小的应先运行。逐个模拟退出，检查队列最终确实为空。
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
    // 另用 64 位保存本次测试中不会回绕的累计值，每次遍历找最小值作为参照。
    // 即使堆里的 32 位数回绕了几百次，两边选中的进程和更新后的低 32 位也应相同。
    unsigned int best = 0;
    for (unsigned int i = 1; i < PEERS; i++)
        if (pass[i] < pass[best])
            best = i;
    assert(p == &peers[best]);
    pass[best] += 0x7fffffffU / (best + 1);
    assert((uint32_t)pass[best] == p->lab6_stride);
}

// 模拟五个进程始终想运行，权重之比为 1 到 5。把权重同比放大，检查极大值时份额是否仍正确。
static void saturated(const struct sched_class *sc, uint32_t unit)
{
    reset(sc);
    uint64_t pass[PEERS] = {0};
    // 大权重的公平调度用例从接近 64 位上限处开始，特意让虚拟时间跨过零点。
    if (unit > 1)
        queue.min_vruntime = ~0ULL - 999;
    for (unsigned int i = 0; i < PEERS; i++)
    {
        peers[i].lab6_priority = unit * (i + 1);
        ready(&peers[i]);
    }
    // 每轮循环只模拟一拍。没有运行者或运行者已请求换人时才重新选择，其余时候接着跑。
    // 例如轮转时一人用满 5 拍，前后 5 次 tick 只需要 1 次 dispatch。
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
        // 权重总和为 15。轮转应五人均分，步长与公平调度允许偏离目标至多一个时间片。
        // 抽签存在随机波动，只记录分布。无论哪种策略，都要确认总拍数没丢也没重复。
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
    // 固定总共主动让出 5000 次，不插入时钟中断。A 每轮只用 B 四分之一的时间。
    // 步长调度应让两者得到相同轮数，公平调度应让两者得到相同的实际运行时间。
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

// 检查在两次时钟中断之间修改权重的情况。处理器已经运行了一段时间，即使还没满一拍也要计费。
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
    // A 先按权重 1 用了四分之一拍，此时到来的 B 继承刚结清的虚拟时间。
    // A 的新权重为 2，随后一整拍折算为半拍，是之前的两倍。加上原值，合计为 paid 的三倍。
    assert(paid > 0 && b->vruntime == paid);
    tick();
    assert(a->vruntime == 3 * paid);
    cprintf("CFS: fractional service, mid-tick reweight and arrival passed.\n");
}

// 让进程每次只用四分之一拍就让出，验证多级反馈队列会把分散的短时运行加在一起。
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
    // 四次各用四分之一拍就耗尽了最高层额度，A 应降级，新来的 B 应抢先运行。
    // 再让 A 睡过第 32 拍的全体提升，验证它醒来时也回到最高层。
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
    // 前后比较空闲页数和内核已分配字节数，确认测试没有遗留分配的内存。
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
