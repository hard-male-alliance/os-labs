#include <default_sched.h>
#include <runqueue.h>

// 抽签调度把权重看成票数，每轮重新抽一张。例如 A 有 1 张，B 有 3 张，B 每轮有四分之三的机会。
// 长期期望份额与步长调度相近，但短时间内可能连续抽中同一位，等待时间也会波动。
static void lottery_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    rq_insert_before(rq, &rq->run_list, proc);
    refill_slice(rq, proc);
    // 只计算在队列里的票。进程出队时扣回同样的数，下一轮才不会抽到无人持有的票。
    rq->total_weight += task_weight(proc);
}

static void lottery_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    rq_unlink(rq, proc);
    rq->total_weight -= task_weight(proc);
}

static uint64_t draw(struct run_queue *rq)
{
    // 每个队列各自维护 SplitMix64 伪随机数状态（Steele、Lea、Flood 的算法，采用 Vigna 的固定增量）。
    // 相同的起点和事件顺序会产生同样的结果，方便回放。即使 4096 个进程各持有 32 位能表示的
    // 最大票数，64 位也装得下总票数。
    uint64_t bound = rq->total_weight;
    // 若从 0 到 9 等概率取数再对 3 取余，0、3、6、9 都余 0，另外两种余数各只出现 3 次。
    // 先舍弃开头的 0，剩下的 9 个数就能均分。
    // 这里的无符号负数会回绕，-bound % bound 正好算出 2 的 64 次方除以总票数的余数。
    uint64_t threshold = -bound % bound;
    uint64_t x;
    do
    {
        // 更新种子，用移位、异或和乘法打散各位。落到要舍弃的区间时就重新抽。
        x = (rq->lottery_seed += 0x9e3779b97f4a7c15ULL);
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
        x ^= x >> 31;
    } while (x < threshold);
    // 剩下的区间长度刚好是总票数的整数倍，取余后每个票号机会相同。
    return x % bound;
}

static struct proc_struct *lottery_pick_next(struct run_queue *rq)
{
    // 先排除空队列，避免抽签时对零取余。
    if (rq->proc_num == 0)
        return NULL;
    uint64_t ticket = draw(rq);
    list_entry_t *head = &rq->run_list;
    // 票号从零开始。依次检查每人手里的票，没抽中就减去他的票数，再看下一位。
    // 例如 A 有 2 张，抽到 2 号票时越过 A，就对应下一人的第 0 张票。
    for (list_entry_t *it = list_next(head); it != head; it = list_next(it))
    {
        struct proc_struct *proc = le2proc(it, run_link);
        if (ticket < task_weight(proc))
            return proc;
        ticket -= task_weight(proc);
    }
    // 正常情况下循环内就会返回，走到这里说明总票数和实际排队情况不一致。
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
