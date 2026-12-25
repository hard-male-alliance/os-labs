#include <clock.h>
#include <default_sched.h>
#include <runqueue.h>

/*
 * 五种策略共用一条链表。先来先服务（FIFO）直接排队尾。短作业优先（SJF）、
 * 最短剩余时间优先（SRTF）和固定优先级在等待期间排序依据不变，入队时就排好。
 * 最高响应比优先（HRRN）的分数会随着等待而改变，到选择时才逐个比较。
 * 队列规模较小，允许一次操作最多查看全部 n 个进程。扫描的最坏时间复杂度为 O(n)，
 * 意思是在最坏情况下，队列长度翻倍，要检查的节点数也跟着翻倍。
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
    // 非抢占式调度仍然统计运行时间，但时钟不会强制换人。进程退出、阻塞（等待某件事）
    // 或主动让出时才轮到下一位。因此一个一直空转的进程可能永远占着处理器。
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

// rank 返回排序用的数值，越小越靠前。遇到相同的值继续向后走，让先到者先运行。
static void insert_ordered(struct run_queue *rq, struct proc_struct *proc, rank_fn rank)
{
    uint64_t key = rank(proc);
    list_entry_t *pos = list_next(&rq->run_list);
    while (pos != &rq->run_list && rank(le2proc(pos, run_link)) <= key)
        pos = list_next(pos);
    rq_insert_before(rq, pos, proc);
}

// 如果创建进程时没给出预计用时，就排在有估计值的进程之后。
// 用 64 位全 1 代表“未知”，比 fork_job 能传入的任何 32 位估计值都大。
#define UNKNOWN (~0ULL)

static uint64_t job_size(const struct proc_struct *proc)
{
    return proc->burst_estimate ? proc->burst_estimate : UNKNOWN;
}

// 短作业优先比较预计总用时。即便后来有更短的作业到达，也不会中断当前进程。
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
    // 把预计节拍数换算成计时器单位，才能减去已运行时间。估计值只是提示，超时也能继续执行。
    // 一旦超时就与未知时长的进程一起轮转，否则剩余时间一直为零会让它永远排在最前面。
    uint64_t estimate = (uint64_t)proc->burst_estimate * TICK_CYCLES;
    return estimate > proc->runtime ? estimate - proc->runtime : UNKNOWN;
}

static void srtf_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    insert_ordered(rq, proc, remaining);
    refill_slice(rq, proc);
    // 创建子进程可能发生在两拍之间。若新进程剩余用时更短，就请求抢占，
    // 即让当前进程提前交出处理器。系统调用返回用户态前会检查这个请求。
    if (rq->running && remaining(proc) < remaining(rq->running))
        rq->running->need_resched = true;
}

static void srtf_tick(struct run_queue *rq, struct proc_struct *proc)
{
    // 尚有预计余量的进程继续运行。未知时长的进程按时间片轮转，若有已知时长的进程在等就让路。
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
    // 按位取反把“大权重优先”转换成“小数值优先”，从而复用上面的有序插入。
    return ~task_weight(proc);
}

static void prio_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    insert_ordered(rq, proc, priority_rank);
    refill_slice(rq, proc);
    // 新来的进程优先级严格更高才触发抢占，同级要排队。
    if (rq->running && task_weight(proc) > task_weight(rq->running))
        rq->running->need_resched = true;
}

static void prio_reweight(struct run_queue *rq, struct proc_struct *proc, uint32_t weight)
{
    // 改完优先级可能会落在队首之后。调用方还没写回新值，因此直接比较参数 weight。
    struct proc_struct *peer = head(rq);
    if (peer && task_weight(peer) > weight)
        proc->need_resched = true;
}

static void prio_tick(struct run_queue *rq, struct proc_struct *proc)
{
    // 不同级别严格按优先级选择，同一级别按时间片轮转。高优先级进程如果一直有活干，
    // 低优先级进程就可能一直等不到，这种现象称为“饥饿”。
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
    // 从本次进入就绪队列开始计等待时间。上次运行和睡眠的时间都不算在内。
    proc->ready_since = rq->ticks;
    fifo_enqueue(rq, proc);
}

static uint32_t service_hint(const struct proc_struct *proc)
{
    // 缺少预计用时时用一个标准时间片估算，保证下面计算响应比的分母大于零。
    return proc->burst_estimate ? proc->burst_estimate : MAX_TIME_SLICE;
}

static struct proc_struct *hrrn_pick_next(struct run_queue *rq)
{
    struct proc_struct *best = head(rq);
    if (best == NULL)
        return NULL;

    // 响应比等于 1 加上“等待时间除以预计用时”。同样等了 6 拍，预计用 2 拍的得 4，
    // 预计用 3 拍的得 3。等得越久，长任务也越有机会。
    // 比较 a/b 和 c/d 时改比 a×d 和 c×b，省去浮点运算。用 128 位数装下 64 位与 32 位的乘积，
    // 只在严格大于时替换，分数相同就保留先来的。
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
