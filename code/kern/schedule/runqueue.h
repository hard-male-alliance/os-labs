#ifndef __KERN_SCHEDULE_RUNQUEUE_H__
#define __KERN_SCHEDULE_RUNQUEUE_H__

#include <assert.h>
#include <proc.h>
#include <sched.h>

// 先清零队列，再把链表表头连到自身。下方用进程控制块（PCB，内核保存进程信息的结构体）
// 的 rq 字段记录它属于哪个队列。只有一个节点的堆和离队节点的父、左、右指针都为空，
// 只看指针分不清两种情况。检查 rq 可以及时发现重复入队。
static inline void rq_init(struct run_queue *rq)
{
    *rq = (struct run_queue){.max_time_slice = MAX_TIME_SLICE};
    list_init(&rq->run_list);
}

// 登记归属并增加人数。assert 检查条件是否成立，失败时停下来报告错误位置。
static inline void rq_attach(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == NULL);
    proc->rq = rq;
    rq->proc_num++;
}

// 离队要同时撤销归属和扣减人数，防止从错误的队列删除或把无符号计数减到零以下。
static inline void rq_detach(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq && rq->proc_num > 0);
    proc->rq = NULL;
    rq->proc_num--;
}

// 循环链表首尾相接，表头是永远存在的占位节点。在表头前插入就是追加到队尾，空表也适用。
// 若 pos 是普通节点，则新进程排在它前面，可用来维护有序队列。
static inline void rq_insert_before(struct run_queue *rq, list_entry_t *pos, struct proc_struct *proc)
{
    assert(list_empty(&proc->run_link));
    rq_attach(rq, proc);
    list_add_before(pos, &proc->run_link);
}

// 删除后让节点重新指向自己，下次入队时才能通过 list_empty 检查。
static inline void rq_unlink(struct run_queue *rq, struct proc_struct *proc)
{
    assert(!list_empty(&proc->run_link));
    rq_detach(rq, proc);
    list_del_init(&proc->run_link);
}

// le2proc 根据链表节点在结构体内的位置，反推出包含它的进程控制块地址。
static inline struct proc_struct *rq_first(list_entry_t *head)
{
    return list_empty(head) ? NULL : le2proc(list_next(head), run_link);
}

// 轮转和步长调度选择进程的方式不同，时间片却可以共用这套规则。
// 例如一片有 5 拍，运行 2 拍后主动让出处理器，再入队还剩 3 拍。
// 保留余量，防止进程靠频繁让出或短暂睡眠反复领满时间片。
static inline void refill_slice(struct run_queue *rq, struct proc_struct *proc)
{
    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice)
        proc->time_slice = rq->max_time_slice;
}

static inline void tick_slice(struct proc_struct *proc)
{
    if (proc->time_slice > 1)
    {
        proc->time_slice--;
        return;
    }
    // 时间片用尽时先请求重新调度。内核返回用户态之前还可能再来一次中断，
    // 因此余量最低保持在零，直到 schedule 处理这个请求。
    proc->time_slice = 0;
    proc->need_resched = true;
}

// 没有设置权重时按 1 计算，保证每个参与分配的进程都有份额。
static inline uint32_t task_weight(const struct proc_struct *proc)
{
    return proc->lab6_priority ? proc->lab6_priority : 1;
}

// 内核实际运行时和回放预设事件时都按这三步做。先将仍可运行的上一位放回队列，
// 再选出下一位并立刻移出，最后更新统计和 running。入队时 running 仍指向上一位，
// 策略据此区分“刚用完处理器”和“新来排队”。NULL 表示空闲。
static inline struct proc_struct *rq_dispatch(struct run_queue *rq, const struct sched_class *policy)
{
    struct proc_struct *prev = rq->running;
    if (prev != NULL && prev->state == PROC_RUNNABLE)
        policy->enqueue(rq, prev);

    // 即使只有一个进程，也要让它重新参与选择，这样策略才能补时间片并记账。
    struct proc_struct *next = policy->pick_next(rq);
    if (next != NULL)
    {
        assert(next->state == PROC_RUNNABLE);
        policy->dequeue(rq, next);
        rq->dispatches++;
    }
    // 保持原进程时无需切换。进出空闲也算一次切换，只有选到非空闲进程才增加 dispatches。
    if (prev != next)
        rq->switches++;
    rq->running = next;
    return next;
}

void sched_replay(void);

#endif
