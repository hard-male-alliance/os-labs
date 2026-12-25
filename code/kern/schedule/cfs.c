#include <clock.h>
#include <default_sched.h>
#include <runqueue.h>

/*
 * 实验六挑战二，单硬件线程、单层进程的完全公平调度（CFS）。
 * 把实际运行时间按权重折算为“虚拟运行时间”。同样跑 2 拍，权重为 2 的进程
 * 只增加权重为 1 的进程一半的虚拟时间。总是优先选虚拟时间最小的进程。
 * Linux 6.1 的 kernel/sched/fair.c 中，__pick_first_entity 用红黑树（一种能保持平衡的有序二叉树）
 * 保存候选者，并记住最左节点的位置，以便快速找到虚拟时间最小的候选者。
 * 本实验只需找最小值和删除指定节点，复用进程内嵌的斜堆节点。多次更新平均下来开销
 * 随进程数按对数增长。粗略理解，进程数翻倍，平均只多做常数次比较，但一次操作也可能遍历全树。
 */

// 先放大 65536 倍再除以权重。实验中 10 毫秒对应 100000 个计时单位，乘积超过 2 的 32 次方，
// 即使权重取最大值，完整一拍也能让虚拟时间前进。相差小于半圈（2 的 63 次方）时，
// 先做无符号减法再看差的符号，就能判断两个跨过零点的时间谁在前。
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
    // 虚拟时间相同时按进程号排序，保证可重复。斜堆明确检查是否等于 -1，
    // 因此用两个比较结果相减，得到 -1、0 或 1，直接减进程号可能得到 -7 等其他值。
    return (p->pid > q->pid) - (p->pid < q->pid);
}

// 根节点排在最前。通过它在进程结构体中的位置找回所属进程，空堆没有候选者。
static struct proc_struct *first(const struct run_queue *rq)
{
    return rq->lab6_run_pool ? le2proc(rq->lab6_run_pool, lab6_run_pool) : NULL;
}

static void account(struct proc_struct *proc)
{
    // 公共代码只累计实际占用处理器的时间。减去已经折算的部分，主动提前让出时也能计入用时。
    // 若刚处理过一个节拍就立刻入队，差值为零，不会重复记账。只在进程不在堆里时改排序值。
    uint64_t elapsed = proc->runtime - proc->accounted_runtime;
    if (elapsed == 0)
        return;
    // 把除法余数带到下一次。即使每次只运行四分之一拍就让出，固定权重下四次相加
    // 也应与完整一拍相同，否则权重大时每一小段都可能被舍成零。
    uint32_t weight = task_weight(proc);
    uint64_t scaled = elapsed * VUNIT + proc->vruntime_remainder;
    proc->vruntime += scaled / weight;
    proc->vruntime_remainder = scaled % weight;
    proc->accounted_runtime = proc->runtime;
}

static void update_curr(struct run_queue *rq, struct proc_struct *proc)
{
    account(proc);
    // 当前进程在堆外，要将它与堆顶等待者一起比较，取较小的虚拟时间作为基准。
    // 改权重时也要更新基准，因为下一个时钟中断之前可能有新进程到来。
    const struct proc_struct *peer = first(rq);
    rq->min_vruntime = proc->vruntime;
    if (peer && before(peer->vruntime, proc->vruntime))
        rq->min_vruntime = peer->vruntime;
}

static void cfs_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    rq_attach(rq, proc);
    // 创建进程可能发生在两个节拍之间。先把正在运行的进程结算到此刻，
    // 才能确定新进程应该从哪个虚拟时间起跑。
    if (rq->running && proc != rq->running)
        update_curr(rq, rq->running);
    account(proc);
    // 新进程或睡了很久的进程从当前基准开始，避免它为了追赶历史进度而连续占用处理器。
    // 若睡前已经用得比别人多，保留较大的虚拟时间，睡一觉不能抹掉这部分记录。
    if (proc->runtime == 0 || before(proc->vruntime, rq->min_vruntime))
    {
        proc->vruntime = rq->min_vruntime;
        proc->vruntime_remainder = 0;
    }

    rq->lab6_run_pool = skew_heap_insert(rq->lab6_run_pool, &proc->lab6_run_pool, cfs_compare);
    rq->total_weight += task_weight(proc);
}

// 选中者离开堆后，等待者总权重也要扣掉它的份额。
static void cfs_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    rq_detach(rq, proc);
    rq->lab6_run_pool = skew_heap_remove(rq->lab6_run_pool, &proc->lab6_run_pool, cfs_compare);
    skew_heap_init(&proc->lab6_run_pool);
    rq->total_weight -= task_weight(proc);
}

static uint64_t period(const struct run_queue *rq, unsigned int nr)
{
    // 希望在一个周期内让各进程都有机会运行。人多时把周期拉长到至少每人一拍，
    // 否则定时器还没来得及触发，计划的时间就已经过去。
    unsigned int target = rq->max_time_slice;
    return nr > target ? nr : target;
}

static int budget(const struct run_queue *rq, unsigned int nr, uint32_t weight, uint64_t load)
{
    // 本轮额度约为“周期乘以本进程权重，再除以总权重”。加上分母减一实现向上取整。
    // 每轮最多给一个标准时间片，避免其他人等太久。长期份额靠虚拟时间调节。
    // 例如周期为 5 拍、总权重为 3，本进程占 1 份。5 除以 3 向上取整是 2，所以这轮给它 2 拍。
    int slice = (period(rq, nr) * weight + load - 1) / load;
    return slice < rq->max_time_slice ? slice : rq->max_time_slice;
}

static struct proc_struct *cfs_pick_next(struct run_queue *rq)
{
    struct proc_struct *next = first(rq);
    if (next == NULL)
        return NULL;

    // 现在获选者还在队列里，人数和总权重都包含它，正适合计算本轮额度。
    rq->min_vruntime = next->vruntime;
    next->time_slice = budget(rq, rq->proc_num, task_weight(next), rq->total_weight);
    return next;
}

static void cfs_reweight(struct run_queue *rq, struct proc_struct *proc, uint32_t new_weight)
{
    // 先按旧权重结清用时。新额度只允许缩短本轮剩余时间，防止反复调用改权重接口续满时间片。
    update_curr(rq, proc);
    // 小数部分原来是“余数除以旧权重”。换成新分母时也要按比例换算分子。
    proc->vruntime_remainder = (uint64_t)proc->vruntime_remainder * new_weight / task_weight(proc);
    // 运行者在队列外，计算总人数和总权重时要把它加回来。
    int slice = budget(rq, rq->proc_num + 1, new_weight, rq->total_weight + new_weight);
    if (slice < proc->time_slice)
        proc->time_slice = slice;
}

static void cfs_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    update_curr(rq, proc);
    if (proc->time_slice > 0)
        proc->time_slice--;

    // 即使只有一个进程也继续计时，但无需重新选人。时间片耗尽后保持零，
    // 如有新的等待者，下一个节拍就可以触发调度。
    if (rq->proc_num == 0)
        return;

    // 其他进程醒来或权重改变后，旧额度可能过长。实际份额与权重成正比，折成虚拟时间又除以权重，
    // 二者抵消，所以每人理想的虚拟时间增量相同。额度耗尽，或比最小值领先超过这个增量，就让出。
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
