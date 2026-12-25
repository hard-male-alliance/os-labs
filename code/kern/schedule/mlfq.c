#include <clock.h>
#include <default_sched.h>
#include <runqueue.h>

// 多级反馈队列（MLFQ）根据进程过去用了多少处理器时间调整级别。第 0 层优先级最高，
// 新进程先在这里快速得到响应。连续用满额度的进程逐层降级，每轮可以多跑一会儿。
// 每过 32 个非空闲节拍，把等待者都提回最高层，防止短任务不断到来让底层进程一直等。
#define BOOST_TICKS 32U

static void mlfq_init(struct run_queue *rq)
{
    rq_init(rq);
    // 每层都有独立的循环链表，空表的前后指针都指向表头自身。
    for (unsigned int i = 0; i < MLFQ_LEVELS; i++)
        list_init(&rq->levels[i]);
}

static void grant(struct run_queue *rq, struct proc_struct *proc, unsigned int level)
{
    // 左移 level 位得到 1、2、4 拍，再用全局时间片上限截断。
    // 记下当前属于第几轮提升，以及累计运行时间达到多少时耗尽本层额度。
    int quantum = 1 << level;
    proc->level = level;
    proc->boost_epoch = rq->ticks / BOOST_TICKS;
    proc->time_slice = quantum < rq->max_time_slice ? quantum : rq->max_time_slice;
    proc->level_end = proc->runtime + (uint64_t)proc->time_slice * TICK_CYCLES;
}

static void mlfq_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    // 按实际累计运行时间扣额度，即使反复赶在中断前主动让出处理器，也无法一直留在最高层。
    // 第一次入队或睡眠期间错过了全体提升，就从第 0 层开始。用完额度才降级，已到底层则留在原层。
    if (!proc->level_end || proc->boost_epoch != (uint32_t)(rq->ticks / BOOST_TICKS))
        grant(rq, proc, 0);
    else if (proc->runtime >= proc->level_end)
    {
        unsigned int next = proc->level + 1;
        grant(rq, proc, next < MLFQ_LEVELS ? next : proc->level);
    }

    // 同层排到队尾。层号越小越优先，如果比当前进程更优先，就请求重新调度。
    rq_insert_before(rq, &rq->levels[proc->level], proc);
    if (rq->running && proc->level < rq->running->level)
        rq->running->need_resched = true;
}

static struct proc_struct *mlfq_pick_next(struct run_queue *rq)
{
    // 从最高层向下找，遇到的第一个非空队列的队首就是下一位。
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
    // 各层都属于同一个就绪队列，换层无需增减总人数。先处理第 0 层，避免重复处理后来移上去的节点。
    // 摘下节点会改写它的链接，所以移动前先记住原来的下一个节点。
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
    // 到提升时刻先处理正在排队的进程。运行者此时在队列外，请求重新调度后会在入队时补办提升。
    bool new_epoch = rq->ticks % BOOST_TICKS == 0;
    if (new_epoch)
        boost(rq);
    if (new_epoch || proc->runtime >= proc->level_end)
    {
        proc->time_slice = 0;
        proc->need_resched = true;
        return;
    }
    // 中断到来时进程可能只运行了半拍。剩余拍数向上取整，方便用调试器 GDB 观察。
    // 是否降级仍然用精确的累计运行时间与 level_end 比较。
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
