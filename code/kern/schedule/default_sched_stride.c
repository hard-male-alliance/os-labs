#include <default_sched.h>
#include <runqueue.h>

//lab6 function3 2413077 2410824 2413174  步长调度（Stride）
/*
 * 先分清三个量。权重表示希望分几份处理器时间，步长表示每次获选要加多少，
 * 累计值记录这些步长的和。权重越大，步长越小。
 * 每轮选累计值最小的进程，选中一次就给它加一个步长。讲义中的 lab6_stride
 * 存的是累计值（论文中的 pass），单次增量才是论文中的 stride。
 * 例如把大常数简化为 12，权重为 1 和 3 的进程分别加 12 和 4。后者走得慢，
 * 因而会更常成为最小值。假设 A、B 权重分别为 1 和 3，同分时进程号更小的 A 先行。
 *   初始累计值      A = 0， B = 0
 *   第 1 轮选 A     A = 12，B = 0
 *   第 2 轮选 B     A = 12，B = 4
 *   第 3 轮选 B     A = 12，B = 8
 *   第 4 轮选 B     A = 12，B = 12
 * 两者再次同分。如果都一直就绪且每次用满相同的时间片，B 每四轮能用三轮。
 *
 * 32 位无符号数加到最大值后会绕回零。大家从同一起点出发，每轮只推进最小值，
 * 最多推进 BIG_STRIDE，候选者之间的跨度就小于半圈（2 的 31 次方）。
 * 若刚好隔半圈，从任一方向看距离都相同，就无法判断先后。
 */
#define BIG_STRIDE 0x7fffffffU

static uint32_t stride_step(uint32_t weight)
{
    uint32_t step = BIG_STRIDE / (weight ? weight : 1);
    // 整数除法会舍去小数。即使权重特别大，步长也至少是 1，以免累计值停在原地。
    return step ? step : 1;
}

// 比较器收到的是嵌入进程控制块的堆节点。先找到所属进程，累计值相同时按进程号从小到大排。
static int proc_stride_comp_f(void *a, void *b)
{
    const struct proc_struct *p = le2proc(a, lab6_run_pool);
    const struct proc_struct *q = le2proc(b, lab6_run_pool);
    uint32_t distance = p->lab6_stride - q->lab6_stride;

    // 先做无符号减法。例如从 0xfffffffe 向前走 5 步就是 3，前者减后者得到很大的无符号数，
    // 表示前者落后。斜堆合并时明确检查是否等于 -1，所以不能随便返回一个负数。
    if (distance != 0)
        return (distance > BIG_STRIDE) ? -1 : 1;
    // C 的比较成立时为 1，否则为 0。若 p 的进程号较小，结果就是 0 减 1。
    return (p->pid > q->pid) - (p->pid < q->pid);
}

static void stride_init(struct run_queue *rq)
{
    rq_init(rq);
}

static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    rq_attach(rq, proc);
    refill_slice(rq, proc);

    // 上一位运行者已为本轮加过步长，重新排队时保留该值。新进程或睡醒的进程可能落后好几圈，
    // 先把它的起点对齐到最近一次选中时的累计值，再插入堆，这样比较时仍满足半圈限制。
    if (rq->dispatches != 0 && proc != rq->running)
        proc->lab6_stride = rq->stride_base;
    rq->lab6_run_pool = skew_heap_insert(rq->lab6_run_pool, &proc->lab6_run_pool,
                                         proc_stride_comp_f);
}

static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    rq_detach(rq, proc);
    rq->lab6_run_pool = skew_heap_remove(rq->lab6_run_pool, &proc->lab6_run_pool,
                                         proc_stride_comp_f);
    // 删除操作已经修好剩余的堆。把离队节点的旧指针也清空，调试时就不会误认它仍连在堆里。
    skew_heap_init(&proc->lab6_run_pool);
}

static struct proc_struct *stride_pick_next(struct run_queue *rq)
{
    if (rq->lab6_run_pool == NULL)
        return NULL;

    // 堆顶就是本轮获选者。先记下起点和剩余拍数，再预先加上本轮步长。
    // 把“步长乘拍数”存为 64 位，留给下方中途改权重时重新计算。
    struct proc_struct *next = le2proc(rq->lab6_run_pool, lab6_run_pool);
    uint32_t step = stride_step(next->lab6_priority);
    rq->stride_base = next->lab6_stride;
    rq->stride_quantum = next->time_slice;
    rq->stride_charge = (uint64_t)step * rq->stride_quantum;
    next->lab6_stride += step;

    // 这里已经改动了堆顶的值。调用者必须马上移除这个节点，不能再次查看堆顶来选人。
    // 根下面的两棵子树各自仍有序，删除根时直接合并它们即可。
    return next;
}

// 和轮转调度一样，节拍只管理时间片，步长在选中进程时就已计入。
static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    tick_slice(proc);
}

static void stride_reweight(struct run_queue *rq, struct proc_struct *proc, uint32_t weight)
{
    // fork 创建的子进程第一次得到处理器之后才有机会设置权重。若整片都按初始权重 1 计算，
    // 短实验就会出现明显偏差。只给未用的拍数改价，例如 5 拍用掉 2 拍，
    // 新步长只适用于剩下的 3 拍。先把各段“步长乘拍数”相加，再除以本轮总拍数，
    // 多次修改也不会因为每次整数除法截断而丢掉之前的小数部分。
    // 仍用上面的简化步长。前 2 拍步长为 12，后 3 拍改为 4，
    // 本轮增量就是 (2 × 12 + 3 × 4) / 5，整数除法取 7。每次重算都从同一个起点出发。
    uint64_t left = proc->time_slice;
    rq->stride_charge -= left * stride_step(proc->lab6_priority);
    rq->stride_charge += left * stride_step(weight);
    proc->lab6_stride = rq->stride_base + rq->stride_charge / rq->stride_quantum;
}

struct sched_class stride_sched_class = {
    .name = "stride_scheduler",
    .init = stride_init,
    .enqueue = stride_enqueue,
    .dequeue = stride_dequeue,
    .pick_next = stride_pick_next,
    .proc_tick = stride_proc_tick,
    .reweight = stride_reweight,
};
