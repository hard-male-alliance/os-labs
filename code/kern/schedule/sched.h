#ifndef __KERN_SCHEDULE_SCHED_H__
#define __KERN_SCHEDULE_SCHED_H__

#include <defs.h>
#include <list.h>
#include <skew_heap.h>

#ifndef MAX_TIME_SLICE
#define MAX_TIME_SLICE 5
#endif
#if MAX_TIME_SLICE < 1
#error "A quantum must contain at least one tick"
#endif
#define MLFQ_LEVELS 3

struct proc_struct;

struct run_queue;

// One hart: the core serializes all queue operations by masking local IRQs.
// A class orders ready tasks. The core owns state transitions and switch_to.
struct sched_class
{
    const char *name;
    void (*init)(struct run_queue *rq);
    void (*enqueue)(struct run_queue *rq, struct proc_struct *proc);
    void (*dequeue)(struct run_queue *rq, struct proc_struct *proc);
    // A successful pick commits to this dispatch. Dequeue the result immediately:
    // a policy such as Stride may already have charged the node at the heap root.
    struct proc_struct *(*pick_next)(struct run_queue *rq);
    void (*proc_tick)(struct run_queue *rq, struct proc_struct *proc);
    // Optional extension: settle service at the old price before the caller
    // changes its weight. The caller is running, so its node is off the queue.
    void (*reweight)(struct run_queue *rq, struct proc_struct *proc, uint32_t weight);
};

struct run_queue
{
    list_entry_t run_list;
    unsigned int proc_num;
    int max_time_slice;
    skew_heap_entry_t *lab6_run_pool;

    // The running task is borrowed, never counted in proc_num. This lets a
    // policy compare a new arrival with the incumbent without global current.
    struct proc_struct *running;
    uint64_t ticks, dispatches, switches;
    uint64_t total_weight; // Waiting tasks only, shared by CFS and Lottery
    union
    {
        uint64_t min_vruntime;
        uint64_t lottery_seed;
        struct
        {
            uint32_t stride_base, stride_quantum;
            uint64_t stride_charge;
        };
        list_entry_t levels[MLFQ_LEVELS];
    };
};

void sched_init(void);
void sched_report(void);
void wakeup_proc(struct proc_struct *proc);
void schedule(void);
void sched_class_proc_tick(struct proc_struct *proc);
uint64_t sched_runtime(void);
void sched_set_priority(uint32_t priority);
#endif /* !__KERN_SCHEDULE_SCHED_H__ */
