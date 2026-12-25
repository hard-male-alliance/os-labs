#ifndef __KERN_SCHEDULE_SCHED_H__
#define __KERN_SCHEDULE_SCHED_H__

#include <defs.h>
#include <list.h>
#include <skew_heap.h>

// 轮转调度给每个进程一段运行额度，叫时间片。内核每处理一次定时器中断，就记一个节拍。
// 每拍约 10 毫秒。默认 5 拍约为 50 毫秒，可用 make qemu SCHED=rr QUANTUM=1 改成一拍。
#ifndef MAX_TIME_SLICE
#define MAX_TIME_SLICE 5
#endif
#if MAX_TIME_SLICE < 1
#error "A quantum must contain at least one tick"
#endif
#define MLFQ_LEVELS 3

struct proc_struct;

struct run_queue;

// 调度要回答“下一个让谁用处理器”。先读 sched.c 的 schedule，再看 runqueue.h 的 rq_dispatch。
// 下表里每个形如 (*名字) 的成员都是函数指针。换一张表，就换了一套选择进程的规则。
// 各策略负责排列就绪进程，公共代码负责改变进程状态和切换上下文（保存和恢复寄存器等）。
// 本实验只有一个硬件线程，即同一时刻只能执行一条指令流。操作队列时暂时屏蔽本地中断，
// 防止更新到一半被打断。多核上还要防止其他核同时修改队列。
struct sched_class
{
    const char *name;
    void (*init)(struct run_queue *rq);                               // 建好空队列，设置策略的初值
    void (*enqueue)(struct run_queue *rq, struct proc_struct *proc);  // 把可以运行的进程加入候选集合
    void (*dequeue)(struct run_queue *rq, struct proc_struct *proc);  // 从候选集合中移除指定进程
    // 选中后必须马上让该进程出队。以 Stride 为例，选中时就已经更新了堆顶的累计值，
    // 此时再选一次可能重复记账。没有候选者就返回 NULL（空指针）。
    struct proc_struct *(*pick_next)(struct run_queue *rq);
    // 普通进程运行时，每个时钟节拍调用一次，判断是否需要重新调度。
    void (*proc_tick)(struct run_queue *rq, struct proc_struct *proc);
    // 可选的改权重操作。权重表示希望分到的处理器份额，调用时进程正在运行，已离开队列。
    // 先按旧权重结清用过的时间，再由调用方写入新权重。
    void (*reweight)(struct run_queue *rq, struct proc_struct *proc, uint32_t weight);
};

// 就绪队列保存“已经可以运行、正在等处理器”的进程。不同策略可以用链表或堆组织它们。
struct run_queue
{
    list_entry_t run_list;             // 循环链表的表头，本身不代表进程
    unsigned int proc_num;             // 正在排队的进程数
    int max_time_slice;                // 一个标准时间片包含多少拍
    skew_heap_entry_t *lab6_run_pool;  // 斜堆的根，按比较规则排在最前的节点

    // running 只记录处理器当前交给了谁，稳定状态下不计入 proc_num。
    // 新进程到来时，策略可直接和它比较。空闲时这里是 NULL。
    struct proc_struct *running;
    // 依次统计非空闲节拍数、选中普通进程的次数、切换进程的次数（包括进出空闲）。
    uint64_t ticks, dispatches, switches;
    uint64_t total_weight;  // 排队进程的权重之和，公平调度和抽签调度都要用
    // 联合体的成员共用同一段内存。每次启动只用一种策略，读写与它对应的成员即可。
    union
    {
        uint64_t min_vruntime;  // 公平调度的虚拟时间基准
        uint64_t lottery_seed;  // 产生下一次抽签结果的状态
        struct
        {
            uint32_t stride_base, stride_quantum;  // 本轮开始时的累计值、预留拍数
            uint64_t stride_charge;                // 各段步长乘以对应拍数后求和
        };
        list_entry_t levels[MLFQ_LEVELS];  // 多级反馈队列的各层表头
    };
};

void sched_init(void);
void sched_report(void);
void wakeup_proc(struct proc_struct *proc);
void schedule(void);
void sched_class_proc_tick(struct proc_struct *proc);
uint64_t sched_runtime(void);
void sched_set_priority(uint32_t priority);
#endif  /* 头文件保护结束，宏名为 __KERN_SCHEDULE_SCHED_H__ */
