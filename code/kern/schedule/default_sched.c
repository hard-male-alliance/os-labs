#include <default_sched.h>
#include <runqueue.h>

//lab6 function2 2413077 2410824 2413174  时间片轮转调度（RR）
// 大家依到达顺序排队。每次选队首，时间片用完仍可运行就重新排到队尾。
static void RR_init(struct run_queue *rq)
{
    rq_init(rq);
}

static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    // 刚被唤醒的进程和交回处理器的可运行进程都去队尾。
    // 例如 A 运行时 B、C 在等，A 用完时间片后，队列就变成 B、C、A。
    rq_insert_before(rq, &rq->run_list, proc);
    // 只有用完或余量不合理才补满。进程若在还剩两拍时主动让出，下次仍从两拍开始。
    refill_slice(rq, proc);
}

static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    // 按传入的进程摘除指定节点，不能假定它一定在队首。只动 run_link，
    // 保留进程总表和按进程号查询的哈希表各自使用的链接。
    rq_unlink(rq, proc);
}

static struct proc_struct *RR_pick_next(struct run_queue *rq)
{
    // 这里只选队首，出队由公共代码另行调用。空队列返回 NULL，
    // 让公共代码安排空闲进程，空闲进程自己无需排队。
    return rq_first(&rq->run_list);
}

static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    // 每拍扣减余量。中断可能恰好打断内核更新数据的过程，
    // 所以时间用尽时先标记 need_resched，由中断返回路径判断何时可以切换。
    tick_slice(proc);
}

// 通过函数表把上面的实现交给调度框架。rr 策略不按权重分配时间，所以没有改权重回调。
struct sched_class default_sched_class = {
    .name = "RR_scheduler",
    .init = RR_init,
    .enqueue = RR_enqueue,
    .dequeue = RR_dequeue,
    .pick_next = RR_pick_next,
    .proc_tick = RR_proc_tick,
};
